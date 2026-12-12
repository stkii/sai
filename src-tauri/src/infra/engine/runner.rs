use std::path::{
    Path,
    PathBuf,
};
use std::process::Command;

use serde_json::{
    Value,
    json,
};

use crate::infra::process::exchange_json;
use crate::models::{
    AnalysisResult,
    ParsedTable,
};

/// C++ の分析エンジン (src-cpp/) を子プロセスとして実行する。
#[derive(Clone)]
pub struct EngineRunner {
    engine_path: PathBuf,
}

impl EngineRunner {
    pub fn new(engine_path: PathBuf) -> Self {
        Self { engine_path }
    }

    pub fn run(&self,
               method: &str,
               table: &ParsedTable,
               options: Value)
               -> Result<AnalysisResult, String> {
        let input = json!({
            "method": method,
            "headers": table.headers,
            "rows": table.rows,
            "options": options,
        });

        let body = exchange_json(Command::new(&self.engine_path),
                                 &input,
                                 "分析エンジン",
                                 "分析エンジンの起動失敗")?;
        serde_json::from_str::<AnalysisResult>(&body)
            .map_err(|e| format!("分析エンジン出力 JSON のパース失敗: {e}\n--- raw ---\n{body}"))
    }
}

impl EngineRunner {
    /// SPSS (.sav) を読み、全セルを文字列にした表を返す。
    pub fn read_sav(&self,
                    path: &Path)
                    -> Result<ParsedTable, String> {
        let input = json!({
            "method": "read_sav",
            "options": { "path": path.to_string_lossy() },
        });

        let body = exchange_json(Command::new(&self.engine_path),
                                 &input,
                                 "SPSS ファイルの読込",
                                 "分析エンジンの起動失敗")?;
        serde_json::from_str::<ParsedTable>(&body)
            .map_err(|e| format!("SPSS 読込結果のパース失敗: {e}\n--- raw ---\n{body}"))
    }
}

/// 開発時は build.rs がビルドしたもの、配布版はアプリの実行ファイルと同じ場所の
/// sidecar を使う。
pub fn engine_path(development: bool) -> Result<PathBuf, String> {
    if development {
        return Ok(PathBuf::from(env!("SAI_ENGINE_DEV_PATH")));
    }
    let executable = std::env::current_exe().map_err(|e| format!("実行ファイルの位置の解決失敗: {e}"))?;
    let directory = executable.parent()
                              .ok_or_else(|| "実行ファイルの親ディレクトリ解決失敗".to_string())?;
    Ok(directory.join(format!("sai-engine{}", std::env::consts::EXE_SUFFIX)))
}
