# コーディング規則の強制（Lint）

（このフォルダのページの一覧は[開発ガイドの目次「Lint」](../../DEVELOPMENT.md#lint)）

`.github/workflows/lint.yml` が、`main` への push とすべての PR で
コーディング規則を機械的に強制します（起点は `ci.yml`。[CI](../ci/README.md)）。対象は C/C++ ソースにとどまらず、
**CMake ビルドファイル・GitHub ワークフロー・シェルスクリプト、そしてすべての
テキストファイルの空白／文字コード**まで、それぞれ専用のフォーマッタ／リンタで
チェックします。原因を切り分けやすいよう、チェックごとに独立したジョブに
分かれています。

C/C++ を対象とするジョブ:

- **`clang-format`** — `src/` と `tests/` の**すべての** C/C++ ソースを
  `.clang-format` に照らしてチェックします。`--dry-run --Werror` なので 1 か所
  でも規則に違反すると失敗し、書き換えは行いません。SDK もビルドも不要なので
  高速で、SDK が要る（`#if GS_MAC` / `GS_WIN`）プラットフォーム固有のグルー
  コードも含めて**全ファイル**を対象にできます。
- **`clang-tidy`** — **SDK 非依存の全翻訳単位**、すなわち 2 フェーズのインポート
  コード（`src/core/*.cpp` / `src/parse/*.cpp`）と アップデータロジック
  （`src/UpdaterFlow.cpp`。取り込む `UpdaterParse.h` / `UpdaterHost.h` も
  `HeaderFilterRegex` で対象）に対して静的解析を行います。clang-tidy は翻訳単位を
  実際にコンパイルする必要があり、SDK が不要なこの Linux ランナー上では**実ロジックを
  持つ SDK 非依存コード**を対象にします。`core/` `parse/` はハードコードした一覧では
  なく**グロブ**で集めるので、新しい parse モジュールを追加した時点から対象になります
  （`scripts/lint.sh` も同一の一覧を使います）。`.clang-tidy` は
  `WarningsAsErrors: "*"` なので、検出があれば CI が失敗します。

ソース以外のファイルを対象とするジョブ:

- **`cmake-format`** — `CMakeLists.txt` 群の整形を `.cmake-format.yaml`
  （タブ・100 桁・コメントは再整形しない）に照らして `--check` します。あわせて
  **`cmake-lint`** が CMake のバグを招きやすいパターンを検出します。
- **`actionlint`** — ワークフロー YAML 自体（構文・式・参照アクション・ランナー
  ラベル）を検証し、同梱の **shellcheck** で各 `run:` のインラインスクリプトも
  静的解析します。
- **`shellcheck`** — `scripts/` 配下のスタンドアロンなシェルスクリプト（自動レビューの
  `scripts/review/*.sh` を含む）を解析します（ワークフロー内のインラインスクリプトは
  actionlint が担当）。
- **`ruff`** — 自動レビューのスクリプト（`scripts/review/review.py`）の整形の確認と静的解析
  です。規則は ruff の既定のまま、桁数（100）だけを `scripts/review/ruff.toml` に書いています。
  `scripts/` の他の Python（`tidy-cache-key.py`・`vw-dump-pio-fields.py`）は対象にしません
  （[自動レビュー](../ci/pr-review.md)）。
- **`psscriptanalyzer`**（PSScriptAnalyzer）— Windows 版アップデータとインストーラ
  （`scripts/*.ps1`）の PowerShell 静的解析です。未承認の動詞・未使用パラメータ・危険な null 比較など
  バグを招きやすいパターンを検出します。clang-tidy（`src/` の実ロジックのみ）や
  shellcheck（`scripts/*.sh` のみ）と同じく、テストハーネス（`tests/`）ではなく
  `scripts/` 配下の**本番スクリプト**を対象にします。ルールは
  `PSScriptAnalyzerSettings.psd1`（デフォルト全ルールから、このスクリプトの意図的な
  設計と衝突する数個だけを除外）で管理し、残った検出はすべて CI を失敗させます。
- **`yamllint`** — ワークフローや Dependabot 設定など YAML の構造スタイル
  （インデント・キー重複・記号まわりの空白）を `.yamllint.yaml` に照らして
  チェックします。
- **`editorconfig`**（editorconfig-checker）— **すべての**テキストファイルについて、
  末尾改行・行末空白なし・UTF-8・LF を強制します（フォーマッタがカバーしない衛生面）。
  **PowerShell のスクリプト（`*.ps1`）だけは BOM 付きの UTF-8** です。Windows に標準で
  入っている PowerShell 5.1 は BOM の無いファイルをシステムの ANSI コードページ（日本語の
  Windows なら Shift_JIS）で読むので、日本語の文字が化けて構文エラーになるためです
  （`vw-install.ps1` で実際に起きた）。
  対象規則は `.editorconfig`、実行する検査と除外は `.editorconfig-checker.json`
  で設定します。インデントは各フォーマッタ（clang-format / cmake-format）が
  タブ＋スペース整列で管理するため、この検査ではあえて無効化しています。

SDK 依存コード（`src/draw/` ほか）へ同じ規則をかけるジョブは
[「SDK 依存コードの静的解析」](clang-tidy-sdk.md)、その結果キャッシュは
[「clang-tidy の結果キャッシュ」](clang-tidy-cache.md)にあります。

**採用しているルール:**

- フォーマット（`.clang-format`）— タブインデント（幅 4）、Allman ブレース
  （`{` を次行に置く）、名前空間本体をインデント、ポインタ／参照は型側に寄せる
  （`int* p`）、コード幅 100 桁で折り返し。コメントは再整形しません
  （`ReflowComments: false`）— 手作業で整形された重厚なコメント（日本語・罫線を
  含む）を壊さないためです。
- 静的解析（`.clang-tidy`）— `bugprone-*`、`performance-*`、`portability-*`、`modernize-*`、
  `readability-*`、`misc-*`、`cppcoreguidelines-*`、`clang-analyzer-*` を有効化し、
  スタイル系のノイズ（フォーマットは clang-format が担当）や大規模な無関係リ
  ファクタを要求するチェックは無効化しています。

**ローカルでの実行**（CI と同じチェック）:

```bash
scripts/lint.sh          # チェックのみ（違反があれば非ゼロ終了）
scripts/lint.sh --fix    # その場で自動修正（clang-format -i / clang-tidy --fix /
                         # cmake-format -i / PSScriptAnalyzer -Fix / ruff）。残りは検査のみ
```

`scripts/lint.sh` は CI と同じ全ツールを走らせ、未インストールのツールは
「skip」と表示して飛ばすので、手元に一部しか入っていなくても部分実行できます
（完全なゲートは CI 側）。各ツールのインストール方法は未インストール時に表示
されます。CI が使うバージョンは `lint.yml` 冒頭の `env:` に固定してあります。

`.editorconfig` も用意してあり、多くのエディタがインデント・改行・文字コードを
保存時に合わせるので、CI に到達する前から規則に近い状態を保てます。

> **さらに強化するには（任意）:** コミット前の自動実行に
> [`pre-commit`](https://pre-commit.com/)、追加の C++ 静的解析に
> [`cppcheck`](https://cppcheck.sourceforge.io/) を組み合わせられます。SDK 依存の
> プラグイン本体（`Updater.cpp` など）は CI（`build.yml`）で clang-tidy を掛けて
> いますが、ローカルで掛けたい場合は SDK を用意したうえで
> `-DVW_ENABLE_PCH=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON` でコンフィグし（PCH を
> 切らないと、ビルドしていない database が存在しない `.pch` を指し、全ファイルが
> エラーになります）、`scripts/clang-tidy-sdk.sh -p <そのビルドディレクトリ>` を
> 実行してください（対象の翻訳単位の一覧はこのスクリプトが持っています）。
