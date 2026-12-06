use std::path::PathBuf;
use std::process::Command;
use std::{
    env,
    fs,
};

fn main() {
    // tauri_build は externalBin の実体を要求するため、先にエンジンを用意する。
    build_engine();
    tauri_build::build()
}

/// C++ の分析エンジン (src-cpp/) をビルドし、Tauri の sidecar の置き場所へ複製する。
fn build_engine() {
    println!("cargo:rerun-if-changed=../src-cpp/CMakeLists.txt");
    println!("cargo:rerun-if-changed=../src-cpp/include");
    println!("cargo:rerun-if-changed=../src-cpp/src");
    println!("cargo:rerun-if-changed=../src-cpp/external");
    println!("cargo:rerun-if-env-changed=CMAKE");
    println!("cargo:rerun-if-env-changed=MACOSX_DEPLOYMENT_TARGET");

    let manifest = PathBuf::from(required_env("CARGO_MANIFEST_DIR"));
    let source = manifest.join("../src-cpp");
    let out = PathBuf::from(required_env("OUT_DIR"));
    let build = out.join("engine-build");
    let install = out.join("engine");
    let target = required_env("TARGET");
    let suffix = if target.contains("windows") { ".exe" } else { "" };

    let mut configure = cmake();
    configure.arg("-S")
             .arg(&source)
             .arg("-B")
             .arg(&build)
             .arg("-DCMAKE_BUILD_TYPE=Release")
             .arg("-DBUILD_TESTING=OFF");
    if target.ends_with("apple-darwin") {
        let arch = if target.starts_with("aarch64") {
            "arm64"
        } else {
            "x86_64"
        };
        configure.arg(format!("-DCMAKE_OSX_ARCHITECTURES={arch}"));
        if let Ok(version) = env::var("MACOSX_DEPLOYMENT_TARGET") {
            configure.arg(format!("-DCMAKE_OSX_DEPLOYMENT_TARGET={version}"));
        }
    } else {
        assert_eq!(required_env("HOST"),
                   target,
                   "分析エンジンのクロスコンパイルは macOS 以外では未対応です");
    }
    run(configure);

    let mut compile = cmake();
    compile.arg("--build")
           .arg(&build)
           .args(["--config", "Release", "--parallel"]);
    run(compile);

    let mut copy = cmake();
    copy.arg("--install")
        .arg(&build)
        .args(["--config", "Release", "--prefix"])
        .arg(&install);
    run(copy);

    let built = install.join("bin").join(format!("sai-engine{suffix}"));
    let sidecar = manifest.join("binaries")
                          .join(format!("sai-engine-{target}{suffix}"));
    let bytes = fs::read(&built).unwrap_or_else(|e| panic!("{} を読めません: {e}", built.display()));
    // 内容が同じときは書き換えない。tauri dev の監視が再ビルドを繰り返すのを避ける。
    if fs::read(&sidecar).ok().as_ref() != Some(&bytes) {
        fs::create_dir_all(manifest.join("binaries")).expect("binaries/ を作成できません");
        fs::copy(&built, &sidecar).unwrap_or_else(|e| panic!("{} へ複製できません: {e}", sidecar.display()));
    }
    println!("cargo:rustc-env=SAI_ENGINE_DEV_PATH={}", built.display());
}

fn cmake() -> Command {
    Command::new(env::var_os("CMAKE").unwrap_or_else(|| "cmake".into()))
}

fn run(mut command: Command) {
    let status = command.status().unwrap_or_else(|e| {
                                     panic!("CMake を起動できません (CMake の導入と CMAKE 環境変数を確認してください): {e}")
                                 });
    assert!(status.success(),
            "分析エンジンのビルドに失敗しました: {command:?}");
}

fn required_env(name: &str) -> String {
    env::var(name).unwrap_or_else(|e| panic!("環境変数 {name} がありません: {e}"))
}
