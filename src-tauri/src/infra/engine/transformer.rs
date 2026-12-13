use std::collections::HashMap;

use crate::infra::engine::runner::EngineRunner;
use crate::models::TransformResult;

/// 派生列の計算は C++ の分析エンジンに委譲する。
/// 分析と同じ数値の読み取りを通すため、プレビューに見えている値と
/// 分析が扱う値の解釈がずれない。
pub struct Transformer {
    engine: EngineRunner,
}

impl Transformer {
    pub fn new(engine: EngineRunner) -> Self {
        Self { engine }
    }

    pub fn reverse(&self,
                   columns: &HashMap<String, Vec<String>>,
                   scale_min: f64,
                   scale_max: f64)
                   -> Result<TransformResult, String> {
        self.engine.reverse_items(columns, scale_min, scale_max)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::infra::engine::runner::engine_path;

    fn transformer() -> Transformer {
        Transformer::new(EngineRunner::new(engine_path(true).unwrap()))
    }

    fn column(values: &[&str]) -> HashMap<String, Vec<String>> {
        HashMap::from([("q".to_string(), values.iter().map(|v| v.to_string()).collect())])
    }

    #[test]
    fn reverses_values_and_keeps_blanks() {
        let result = transformer().reverse(&column(&["1", "", "5"]), 1.0, 5.0).unwrap();
        assert_eq!(result.columns["q"], vec!["5", "", "1"]);
        assert_eq!(result.note, None);
    }

    #[test]
    fn reports_values_that_are_not_numbers() {
        let result = transformer().reverse(&column(&["2", "abc"]), 1.0, 5.0).unwrap();
        assert_eq!(result.columns["q"], vec!["4", ""]);
        assert!(result.note.unwrap().contains("q (1件)"));
    }

    #[test]
    fn rejects_values_outside_the_scale() {
        let error = transformer().reverse(&column(&["1", "9"]), 1.0, 5.0).unwrap_err();
        assert!(error.contains("指定した尺度範囲 (1〜5) 外の値があります: q (1件)"),
                "{error}");
    }

    #[test]
    fn rejects_a_scale_that_is_not_a_number() {
        let error = transformer().reverse(&column(&["1"]), f64::NAN, 5.0).unwrap_err();
        assert!(error.contains("尺度の最小値と最大値を数値で指定してください"),
                "{error}");
    }
}
