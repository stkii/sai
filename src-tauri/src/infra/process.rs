use std::io::{
    Read,
    Write,
};
use std::process::{
    Command,
    Stdio,
};
use std::time::Duration;

use serde_json::Value;
use tempfile::NamedTempFile;
use wait_timeout::ChildExt;

/// 分析の子プロセスの実行上限。ハングしたプロセスが UI の busy 状態を固定し続けるのを防ぐ。
const TIMEOUT: Duration = Duration::from_secs(120);

/// `command` の末尾に `<input.json> <output.json>` を足して実行し、output.json の中身を返す。
/// R スクリプトと C++ エンジンが共有する受け渡し規約。`label` はエラーメッセージの主語。
pub fn exchange_json(mut command: Command,
                     input: &Value,
                     label: &str,
                     launch_error: &str)
                     -> Result<String, String> {
    let mut input_file = NamedTempFile::new().map_err(|e| format!("一時ファイル作成失敗: {e}"))?;
    let input_bytes = serde_json::to_vec(input).map_err(|e| format!("JSON 変換失敗: {e}"))?;
    input_file.write_all(&input_bytes)
              .map_err(|e| format!("入力書き込み失敗: {e}"))?;

    let output_file = NamedTempFile::new().map_err(|e| format!("出力ファイル作成失敗: {e}"))?;

    let mut child = command.arg(input_file.path())
                           .arg(output_file.path())
                           .stdin(Stdio::null())
                           .stdout(Stdio::null())
                           .stderr(Stdio::piped())
                           .spawn()
                           .map_err(|e| format!("{launch_error}: {e}"))?;

    // stderr は別スレッドで排出し続ける。パイプが埋まって子プロセスが
    // 書き込みブロックするのを防ぐ (内容は失敗時のエラーメッセージにのみ使う)
    let stderr_pipe = child.stderr.take();
    let stderr_thread = std::thread::spawn(move || {
        let mut buf = Vec::new();
        if let Some(mut pipe) = stderr_pipe {
            let _ = pipe.read_to_end(&mut buf);
        }
        buf
    });

    let status = match child.wait_timeout(TIMEOUT)
                            .map_err(|e| format!("{label}プロセスの待機失敗: {e}"))?
    {
        Some(status) => status,
        None => {
            let _ = child.kill();
            let _ = child.wait();
            return Err(format!("{label}の実行が {} 秒を超えたため中断しました", TIMEOUT.as_secs()));
        },
    };

    let stderr_buf = stderr_thread.join().unwrap_or_default();

    if !status.success() {
        let stderr = String::from_utf8_lossy(&stderr_buf);
        return Err(format!("{label}実行失敗 (exit={:?}): {}",
                           status.code(),
                           stderr.trim()));
    }

    std::fs::read_to_string(output_file.path()).map_err(|e| format!("出力読込失敗: {e}"))
}
