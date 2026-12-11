# 開発者向けドキュメント

このドキュメントでは、SAI の開発におけるコーディング規約や、分析手法の追加、テストの方法などに関して記述しています。

## コーディング規約

**TypeScript**

- オブジェクトの定義には、原則として `interface` を使用してください。`Union` / `Tuple` / `Map` やプリミティブ型のエイリアスなど、`type` でなければ表現できない場合にのみ `type` を使用してください。

**Rust**

- `mod.rs` ではなく、モジュールは `<name>.rs` の形式で定義してください。

コミット前に、必ず以下のコマンドでフォーマッターとリンターを実行してください

```zsh
# TypeScript (from root)
pnpm fixall

# Rust (from src-tauri)
cargo +nightly fmt
cargo clippy --fix
```

## C++ 分析エンジン

記述統計、相関、距離、回帰、分散分析、因子分析、信頼性、多次元尺度構成法は C++ のエンジン (`src-cpp/`) が実行します。ビルドには CMake 3.20 以上と C++20 のコンパイラが必要です。アプリのビルド (`cargo build` / `pnpm start` / `pnpm tauri build`) では `src-tauri/build.rs` がエンジンもビルドします。CMake の場所は環境変数 `CMAKE` で指定できます。

エンジン単体のテストは、リポジトリルートから次のように実行します。期待値は `src-cpp/tests/fixtures/` に固定しています。R の出力から作る期待値は `tests/generate_r_fixtures.R`、SPSS の出力から作る `factor_spss.json` は `tests/generate_spss_factor_fixture.R` が生成します (前者は `factor_spss.json` を読みます)。

```zsh
cmake -S src-cpp -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## R の実行環境

SAV の読込と派生列の作成は R が実行します。開発時にアプリが R を起動するときは、`src-r/` を作業ディレクトリにして renv を有効にします。`--vanilla` は使いません (`.Rprofile` が読まれず、renv が有効にならないためです)。

## 分析手法の追加・編集

分析の計算と表は C++ のエンジンに実装します。Rust ではメソッドの登録、Frontend では UI の構築と分析手法の登録を行います。

### 分析手法の追加手順

1. **C++ エンジン** (`src-cpp/`)
   - 数値計算を `include/sai/stats/<topic>.hpp` と `src/stats/<topic>.cpp` に実装します。表、注記、JSON はここに持ち込みません
   - 表と注記の組み立てを `include/sai/methods/<method>.hpp` と `src/methods/<method>.cpp` に実装します
     - 関数は `Run<Method>(columns, rows, options)` の形にします (`RunDescribe` を参考にしてください)
     - 戻り値は `{ sections, n, n_note? }`、各節は `{ title, id?, table: { headers, rows, note? } }` です
     - 失敗は例外で通知します。メッセージはそのまま利用者に表示されます
     - 不正なオプションは既定値で代替せず、エラーにします
   - `src/engine.cpp` の `FindMethod` にメソッド名を追加します
   - `CMakeLists.txt` の `sai_core` にソースを追加します
   - `tests/test_<name>.cpp` を追加し、`tests/CMakeLists.txt` の `foreach` に名前を足します。統計の値は SPSS の出力に揃え、参照値と突き合わせます
   - `docs/methods/<METHOD>.md` に数式と参照元を書きます。SPSS と違う点や、数値の誤差などの制限もここに書きます

   エンジンは、受け取った列をすべて数値に変換してからメソッドへ渡し、数値に変換できなかった値の注記を自動で `n_note` に加えます。文字列の列 (分散分析の要因など) を使う分析は、この経路に乗せられません。`engine.cpp` の `reads_text` と同じように分岐して、読み込んだ行 (`Rows`) をそのまま受け取るメソッドにし、数値化する列と、その注記はメソッドが決めます。

2. **Rust** (`src-tauri/`)
   - `services/analysis.rs` の `ENGINE_METHODS` にメソッド名を追加します。追加しないと、エンジンに届きません
   - 同じファイルのテストに、エンジンで実行されることの確認を足します

3. **Frontend** (`src/`)
   - `shared/types/index.ts` の `Method` union にキーを追加します
   - `analysis/methods/<method>/modal.tsx` に入力 UI と `format<Method>Options()` を実装します
   - options 型は `type` で定義して export します
   - `analysis/methods/<method>/index.tsx` で `defineMethod<'<method>', XxxOptions>({...})` を組み立てて export します (`result.tsx` はカスタム表示が必要な場合のみ)
   - `onExecute` の第 1 引数には、エンジンへ渡す列を漏れなく指定します (options が参照する列も含める)
   - `analysis/methods/index.ts` の `ANALYSIS_METHODS` に登録します

画面にすでにある分析を C++ に移す場合、メソッド名とオプションが変わらなければ Frontend の変更は不要です。
