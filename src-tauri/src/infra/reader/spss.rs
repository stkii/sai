use std::path::Path;

use crate::infra::engine::runner::EngineRunner;
use crate::models::ParsedTable;

/// SPSS (.sav) の読込は C++ の分析エンジンに委譲する。
/// 値ラベルを剥がしたコード値を、文字列のテーブルとして返す。
pub struct SavReader {
    engine: EngineRunner,
}

impl SavReader {
    pub fn new(engine: EngineRunner) -> Self {
        Self { engine }
    }

    pub fn read(&self,
                path: &Path)
                -> Result<ParsedTable, String> {
        self.engine.read_sav(path)
    }
}

#[cfg(test)]
mod tests {
    use std::path::{
        Path,
        PathBuf,
    };

    use super::*;
    use crate::infra::engine::runner::engine_path;

    fn fixture(name: &str) -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../src-cpp/tests/fixtures/sav")
                                             .join(name)
    }

    fn reader() -> SavReader {
        SavReader::new(EngineRunner::new(engine_path(true).unwrap()))
    }

    #[test]
    fn reads_values_as_text_and_missing_as_empty() {
        let table = reader().read(&fixture("basic.sav")).unwrap();
        assert_eq!(table.headers, vec!["x", "s"]);
        assert_eq!(table.rows, vec![vec!["1", "a"], vec!["2.5", "b"], vec!["", "c"]]);
    }

    #[test]
    fn keeps_codes_of_labelled_values() {
        let table = reader().read(&fixture("labelled.sav")).unwrap();
        assert_eq!(table.headers, vec!["sex", "grp"]);
        assert_eq!(table.rows[0], vec!["1", "a"]);
        assert_eq!(table.rows[3], vec!["", "b"]);
    }

    #[test]
    fn reads_japanese_names_and_values() {
        let table = reader().read(&fixture("japanese.sav")).unwrap();
        assert_eq!(table.headers, vec!["質問項目1", "年齢", "氏名"]);
        assert_eq!(table.rows[0], vec!["1", "20", "山田太郎"]);
    }

    #[test]
    fn reports_a_missing_file_with_the_reader_message() {
        let error = reader().read(&fixture("no-such-file.sav")).unwrap_err();
        assert!(error.contains("SPSS ファイルの読込エラー"), "{error}");
    }

    #[test]
    fn explains_that_zlib_compression_is_unsupported() {
        let error = reader().read(&fixture("zlib_compressed.sav")).unwrap_err();
        assert!(error.contains("zsav"), "{error}");
    }
}
