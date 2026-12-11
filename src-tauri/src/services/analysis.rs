use std::sync::Arc;

use serde_json::Value;

use crate::infra::cache::dataset_cache::DatasetCache;
use crate::infra::engine::runner::EngineRunner;
use crate::infra::r::runner::RRunner;
use crate::models::{
    AnalysisResult,
    ParsedTable,
};

/// C++ エンジンへ移行済みのメソッド。ここにないものは R が実行する。
/// エンジンの失敗を R で代替することはしない (利用者に見えないまま計算の実装が替わる)。
const ENGINE_METHODS: &[&str] = &["describe",
                                  "correlation",
                                  "distance",
                                  "regression",
                                  "anova",
                                  "factor",
                                  "reliability",
                                  "mds"];

pub struct AnalysisService {
    cache: Arc<DatasetCache>,
    engine: EngineRunner,
    r: RRunner,
}

impl AnalysisService {
    pub fn new(cache: Arc<DatasetCache>,
               engine: EngineRunner,
               r: RRunner)
               -> Self {
        Self { cache, engine, r }
    }

    pub fn run(&self,
               dataset_key: Option<&str>,
               method: &str,
               variables: &[String],
               options: Option<Value>)
               -> Result<AnalysisResult, String> {
        let options = match options {
            Some(v) if !v.is_null() => v,
            _ => Value::Object(Default::default()),
        };

        let table = match dataset_key {
            Some(key) => {
                let raw = self.cache
                              .get(key)
                              .ok_or_else(|| "データセットが見つかりません (キャッシュ切れ)".to_string())?;
                let matrix_input = method == "mds" && options["source"] == "matrix";
                project_columns(&raw, variables, matrix_input)?
            },
            None => empty_table(),
        };

        if ENGINE_METHODS.contains(&method) {
            self.engine.run(method, &table, options)
        } else {
            self.r.run(method, &table, options)
        }
    }
}

fn empty_table() -> ParsedTable {
    ParsedTable { headers: Vec::new(),
                  rows: Vec::new() }
}

fn project_columns(table: &ParsedTable,
                   variables: &[String],
                   source_order: bool)
                   -> Result<ParsedTable, String> {
    if variables.is_empty() {
        return Err("変数が選択されていません".into());
    }
    let mut indices: Vec<usize> = variables.iter()
                                           .map(|v| {
                                               table.headers
                                                    .iter()
                                                    .position(|h| h == v)
                                                    .ok_or_else(|| format!("変数 '{v}' が見つかりません"))
                                           })
                                           .collect::<Result<_, _>>()?;
    // 行列の行は元データ順。列だけ選択順にすると別の非類似度行列になってしまう。
    if source_order {
        indices.sort_unstable();
    }

    let headers = indices.iter().map(|&i| table.headers[i].clone()).collect();
    let rows = table.rows
                    .iter()
                    .map(|row| indices.iter().map(|&i| row[i].clone()).collect())
                    .collect();
    Ok(ParsedTable { headers, rows })
}

#[cfg(test)]
mod tests {
    use std::path::PathBuf;

    use serde_json::json;

    use super::*;
    use crate::infra::engine::runner::engine_path;

    #[test]
    fn migrated_methods_run_on_the_engine_without_r() {
        let cache = Arc::new(DatasetCache::new());
        let key = "test".to_string();
        cache.insert(key.clone(), table());
        // R 側は存在しない場所を指すため、R に振り分けられると失敗する。
        let service = AnalysisService::new(cache,
                                           EngineRunner::new(engine_path(true).unwrap()),
                                           RRunner::new(PathBuf::from("/nonexistent/cli.R")));
        let result = service.run(Some(&key),
                                 "describe",
                                 &["a".into()],
                                 Some(json!({"sort": "default"})))
                            .unwrap();
        assert_eq!(result.sections[0].table.rows[0],
                   ["a", "2", "2.5", "2.121", "1", "2.5", "4"]);
        assert_eq!(result.n, Some(2));

        let result = service.run(Some(&key),
                                 "correlation",
                                 &["a".into(), "b".into()],
                                 Some(json!({"method": "pearson", "na": "pairwise.complete.obs"})))
                            .unwrap();
        assert_eq!(result.sections[0].table.rows[0], ["a", "—", "1"]);
        assert_eq!(result.sections[0].table.note.as_deref(),
                   Some("*** p < .001, ** p < .01, * p < .05"));

        let result = service.run(Some(&key),
                                 "distance",
                                 &["a".into(), "b".into()],
                                 Some(json!({"between": "variables", "measure": "euclid"})))
                            .unwrap();
        assert_eq!(result.sections[0].table.rows[0], ["a", "—", "1.414"]);

        // 2 件では残差の自由度がなく、エンジンのメッセージで失敗する。
        assert!(service.run(Some(&key),
                            "regression",
                            &["a".into(), "b".into()],
                            Some(json!({"dependent": "a"})))
                       .unwrap_err()
                       .contains("観測数に対してモデルの項が多すぎます"));

        // 要因の列は文字列のまま渡り、数値化の失敗として通知されない。
        let groups = ParsedTable { headers: vec!["g".into(), "y".into()],
                                   rows: ["A,4", "A,5", "A,7", "B,6", "B,8", "B,9"].iter()
                                                                                   .map(|row| {
                                                                                       row.split(',')
                                                                                          .map(String::from)
                                                                                          .collect()
                                                                                   })
                                                                                   .collect() };
        let groups_key = "groups".to_string();
        service.cache.insert(groups_key.clone(), groups);
        let result = service.run(Some(&groups_key),
                                 "anova",
                                 &["y".into(), "g".into()],
                                 Some(json!({"dependent": "y", "factors": ["g"]})))
                            .unwrap();
        assert_eq!(result.sections[0].table.rows[0],
                   ["g", "1", "8.167", "8.167", "3.5", "0.135"]);
        assert_eq!(result.n, Some(6));
        assert_eq!(result.n_note, None);

        // 2 件では因子分析の観測数が足りず、エンジンのメッセージで失敗する。
        assert!(service.run(Some(&key),
                            "factor",
                            &["a".into(), "b".into()],
                            Some(json!({"method": "PAF", "nfactorsMode": "fixed", "nfactors": 1,
                                        "rotation": "none", "na": "complete.obs"})))
                       .unwrap_err()
                       .contains("有効な観測が不足しています"));

        // a と b は差が一定なので、2 項目の α は 1 になる。
        let result = service.run(Some(&key),
                                 "reliability",
                                 &["a".into(), "b".into()],
                                 Some(json!({"coefficient": "alpha"})))
                            .unwrap();
        assert_eq!(result.sections[0].table.rows[0], ["2", "1"]);

        // 変数が 2 つでは対象が足りず、エンジンのメッセージで失敗する。
        assert!(service.run(Some(&key), "mds", &["a".into(), "b".into()], None)
                       .unwrap_err()
                       .contains("多次元尺度構成法には3つ以上の対象が必要です"));

        assert!(service.run(None, "unknown", &[], None)
                       .unwrap_err()
                       .contains("Rscript"));
    }

    fn table() -> ParsedTable {
        ParsedTable { headers: vec!["a".into(), "b".into(), "c".into()],
                      rows: vec![vec!["1".into(), "2".into(), "3".into()],
                                 vec!["4".into(), "5".into(), "6".into()]] }
    }

    #[test]
    fn projects_selected_columns_in_order() {
        let projected = project_columns(&table(), &["c".into(), "a".into()], false).unwrap();
        assert_eq!(projected.headers, vec!["c", "a"]);
        assert_eq!(projected.rows, vec![vec!["3", "1"], vec!["6", "4"]]);
    }

    #[test]
    fn rejects_empty_selection() {
        let err = project_columns(&table(), &[], false).unwrap_err();
        assert!(err.contains("選択されていません"));
    }

    #[test]
    fn rejects_unknown_variable() {
        let err = project_columns(&table(), &["a".into(), "z".into()], false).unwrap_err();
        assert!(err.contains("'z'"));
    }

    #[test]
    fn matrix_selection_preserves_row_column_correspondence() {
        let matrix = ParsedTable { headers: vec!["A".into(), "B".into(), "C".into()],
                                   rows: vec![vec!["0".into(), "1".into(), "4".into()],
                                              vec!["1".into(), "0".into(), "5".into()],
                                              vec!["4".into(), "5".into(), "0".into()]] };
        let projected = project_columns(&matrix, &["B".into(), "A".into(), "C".into()], true).unwrap();
        assert_eq!(projected.headers, matrix.headers);
        assert_eq!(projected.rows, matrix.rows);
    }
}
