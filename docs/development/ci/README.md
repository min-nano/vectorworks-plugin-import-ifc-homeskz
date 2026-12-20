# 継続的インテグレーション（CI）

（このフォルダのページの一覧は[開発ガイドの目次「CI とリリース」](../../DEVELOPMENT.md#ci-とリリース)）

`.github/workflows/build.yml` がプラグインをビルドします。`main` は保護された
デフォルトブランチで、機能開発は必ず PR 上で行うため、ブランチを二重にビルドしない
ようトリガを分けています。

## 起点（`ci.yml`）と必須のチェック

`build.yml`・`lint.yml`・`test.yml` は単独では起動せず、`.github/workflows/ci.yml` が
呼び出します（`workflow_call`）。起点のイベント（`main` への push・PR）と
`concurrency`（PR では新しい push が実行中のものを停止し、`main` では停止しない）は
`ci.yml` だけが持ちます。

- 呼び出したジョブのチェックの名前は「`<ci.yml のジョブ>` / `<呼び出したジョブ>`」になります
  （`build / build-mac`・`lint / clang-tidy`・`test / coverage` など）。
- **必須のチェックは `result` 1 つです。** `result` は `lint`・`test`・`build` の結果が全て
  `success` であることを確かめます。個々のジョブを必須にすると、ジョブの追加・改名の
  たびにルールセットを直す必要があり、行列のジョブ（`tidy-mac (1)` など）は名前が変わり
  やすいためです。ルールセット（Settings → Rules → Rulesets の `Default`）の
  「Require status checks to pass」には `result` だけを登録します。
- PR では `result` の後に自動レビュー（`review.yml`）を呼び出します（`needs`）。ワークフローを
  跨ぐ `needs` は書けないので、レビューを検査・テスト・ビルドの後に置くために 1 つの
  ワークフローにまとめています（[自動レビュー](pr-review.md)）。
- **CodeQL はワークフローを持たず、リポジトリ設定の既定のセットアップ**（Settings →
  Code security → CodeQL analysis → Default）**で走らせます。** 言語の検出・クエリの更新・
  スケジュールを GitHub に任せ、ワークフローと固定した Action の版を保守しないためです。
  結果はコードスキャンのルール（ルールセット `Default` の「Require code scanning results」）で
  扱われ、`result` とは別に PR のマージを止めます。既定のセットアップを有効にしている間は
  ワークフローからの CodeQL の結果を受け付けないので、`codeql.yml` を書き戻さないでください。
  既定のセットアップは PR の push（`opened`・`synchronize`）で走るので、有効にする前から
  開いていた PR は、次の push まで CodeQL の結果待ちになりマージできません。
- PR では、既定の 3 つのイベント（`opened`・`synchronize`・`reopened`）に `ready_for_review`
  を加えています。下書きからレビュー準備完了へ変えると、検査・テスト・ビルドを実行し直して
  からレビューします（dev プレリリースも公開し直されます）。

## ビルドとリリース（`build.yml`）

- **`main` への push**（マージ）は **stable** リリースをビルドして公開します。
- **PR** はそのブランチをビルドして **dev** プレリリースを公開します。

ワークフローの内容:

- **4 つの並行ジョブ**を持ちます。ビルドの `build-mac`（`macos-15`・Apple Silicon、
  Xcode 16.2）と `build-windows`（`windows-latest`・Visual Studio 2022）、および
  静的解析の `tidy-mac` / `tidy-windows` です。4 つとも**同時**に走り、互いを待ちません
  （clang-tidy はビルドより時間がかかるので、ビルドの中に置かず並走させています。
  詳細は[「SDK 依存コードの静的解析」](../lint/clang-tidy-sdk.md)）。
- **ビルドジョブは対象の Vectorworks の版ごとの行列**です（2026 と 2025）。2026 の行は
  チェック名が従来どおり `build-mac` / `build-windows`、2025 の行は `build-mac (VW 2025)` /
  `build-windows (VW 2025)` です。2025 の行は 2025 の SDK と `-DVW_TARGET_VERSION=2025` で
  ビルドし（[Vectorworks 2025 向けのビルド](../build.md#vectorworks-2025-向けのビルド)）、
  成果物を artifact（`vwlibrary-zips-vw2025` / `vlb-zips-vw2025`）に上げます。`release` は
  それを 2026 用と**同じリリースに版の印を持つ名前**（`<name>.vwlibrary-vw2025.zip` /
  `<name>.vlb-vw2025.zip`）で並べます（名前の形とアップデータの選び方は
  [「Vectorworks の版ごとのアセット」](../auto-update/versions.md)）。`release` は 2025 の行も
  `needs` で待つので、2025 でビルドできない変更はリリースもされません。clang-tidy は
  2026 の SDK でだけ走らせます。
- SDK は一度だけダウンロードし、（トリミングした）SDK を**キャッシュ**するので、大きな
  zip は以降の実行で再ダウンロードされません。強制的に再ダウンロードするには
  `VW_SDK_CACHE_KEY` を上げます。値はプラットフォームと版ごとに 1 つですが（2025 の
  SDK の鍵はビルドジョブの行列にだけあります）、`build.yml` の
  ビルドジョブと `tidy-*` ジョブ、および `ci-debug.yml` に同じ値が書いてあるので、
  **すべて揃えて**変えてください（SDK の同一性として clang-tidy の結果キャッシュの鍵にも
  入ります。[「clang-tidy の結果キャッシュ」](../lint/clang-tidy-cache.md)）。SDK を
  用意する手順そのものは `scripts/fetch-vw-sdk.sh` に 1 つだけあり、4 ジョブと
  `ci-debug.yml` が共有します（キャッシュがヒットしていれば検証だけして抜けます）。
- 各ジョブは**その実行が公開する種類だけ**をビルドします（`-DVW_BUILD_CHANNEL`。
  `main` は `stable`、PR は `dev` ＝ `VW_DEV_BUILD` 付き。名前はどちらも `min-nano-ifc-import`）。コミットで刻印
  （`-DVW_BUILD_VERSION`）して成果物を確認・アップロードします（macOS はさらにアドホック
  署名）。PR ではエフェメラルなマージコミットではなく、PR の **head** コミット（あなたが
  push したもの）をビルドします。
- **ダウンロード可能なリリースを公開**し、アップデータが取得できる安定した URL を用意
  します。1 つのリリースに **macOS と Windows 両方のアセット**が入ります:
  - `main` は **`0.0.0-<短い sha>`** のリリースを公開し、`latest` にします。
  - PR は **`dev-<slug>-<PR 番号>-<短い sha>`** のプレリリースを公開します（タグは
    `scripts/dev-tag.sh` が作る。トークンで公開できないフォーク PR では `release` ジョブごと
    スキップされます）。
  - どちらも資産は `min-nano-ifc-import.vwlibrary.zip` + `min-nano-ifc-import.vlb.zip`（stable と dev は
    同じプラグインで、タグで区別する。[チャンネルごとの挙動](../auto-update/channels.md)）と、
    Vectorworks 2025 用の `min-nano-ifc-import.vwlibrary-vw2025.zip` +
    `min-nano-ifc-import.vlb-vw2025.zip`（[Vectorworks の版ごとのアセット](../auto-update/versions.md)）。
  - どちらのリリースにも、ほかにインストーラとアンインストーラ（`vw-install.sh` /
    `vw-install.ps1` / `vw-uninstall.sh` / `vw-uninstall.ps1`）を単独のアセットとして
    添付します（手動インストールの入口。[配置の仕組み](../auto-update/installer.md)）。

  リリースの公開は独立した **`release` ジョブ**が担当します。このジョブは 4 つのジョブ
  （`build-mac` / `build-windows` / `tidy-mac` / `tidy-windows`）が**すべて**完了してから
  走り（`needs: [build-mac, build-windows, tidy-mac, tidy-windows]`）、両ビルドジョブが
  アップロードした成果物をまとめてダウンロード
  し、**macOS と Windows 両方のアセットを 1 つのリリースに**添付して公開します。公開を
  ビルドから切り出したことで、どちらのプラットフォームも単独でリリースを作らなくなり、
  作成とアタッチが競合することがありません。静的解析ジョブも `needs` に入っているので、
  **ビルドが通っていても clang-tidy が通らなければリリースは公開されません**（解析は
  ビルドと並走しているため、このゲートを保っても所要時間は増えません）。タグはビルドごとに
  新しく付け、付け直しません（同じコミットを公開し直すときだけ同じタグになるので、消してから
  作り直します）。**stable** の公開は GitHub API の長時間障害があってもリトライ
  します（リリースの取りこぼしは気づかれにくいため）。**dev** の公開はリトライ
  しません — dev ビルドはブランチ作業中にしか使わないので、一時的なエラーが出たら
  ジョブを再実行すれば十分です。

  公開に至らない実行 — トークンでリリースを作れない**フォーク PR** や、`main` 以外の
  ref での `workflow_dispatch` — では、**`release` ジョブ自体が起動しません**（ジョブの
  `if` で振り分けているので、成果物のダウンロードも走りません）。スキップされたジョブの
  チェック結論は `skipped` で失敗ではないため、`result` や `ci-wait` の判定には
  影響しません（`build.yml` の他のジョブが成功していれば、`ci.yml` から見た `build` の結果は
  `success` です）。

`.github/workflows/cleanup-dev-release.yml` は、**PR がクローズされたとき**（マージの
有無を問わない）にその PR のプレリリース（末尾が `-<PR 番号>-<短い sha>` のもの）を、タグごと
全て削除し、dev ビルドが
溜まらないようにします。プレリリースは**PR が開いているあいだの成果物**（公開するのは
`build.yml` の `pull_request` 実行だけ）なので、PR が閉じた時点が役目の終わりです。
以前はブランチ削除（`delete` イベント）を合図にしていましたが、それだと**ブランチを
残したままマージした PR**や**マージせず閉じた PR**のプレリリースが残り続け、逆に PR を
持たないブランチの削除でも起動していました。

`pull_request` の `closed` で起動するため、ワークフローの実体は PR のマージ ref
（head を base にマージしたもの）側のコピーから実行されます。したがってこのワーク
フローを変えたときは、その変更が `main` に入って初めて有効になり、それ以前から開いている
PR も、マージ ref が新しい `main` に対して再生成された時点で新しい版を使います。フォークからの PR は
（そもそも `build.yml` がプレリリースを公開しないので）ジョブの `if` で除外します。

これと対になる取り決めが `build.yml` 側にもあります。ビルドの実行中に PR が閉じられると、
片付けの側は「まだ公開されていないプレリリース」を探して空振りするので、その後にビルドが
公開すると**誰も消さないプレリリース**が残ります。これを避けるため、dev の公開ステップは
**PR がまだ open か**を公開の前後で確かめます（以前はブランチの存在を確認していました）。

`.github/workflows/stable-release-healthcheck.yml` はスケジュール（6 時間ごと）で
安全網として実行されます。最新のリリース（`latest`）が `main` の先頭からずれている
場合 — つまり main のリリースの公開を取りこぼした場合 — `main` で `build.yml` を呼び出して
（`workflow_call`）再ビルド・再公開します。呼び出すジョブは `ci.yml` の `main` の実行と同じ
`concurrency` のグループ（`ci-refs/heads/main`）に入れ、main への push のビルドと 1 つずつ順に
公開します（グループ名は固定で書いているので、`ci.yml` の式を変えたら合わせます）。呼び出された
`build.yml` から見えるイベントは `schedule` / `workflow_dispatch` なので、`release` ジョブは
`main` でのこの 2 つも stable の公開の対象にしています。スケジュール起動のワークフローはデフォルトブランチから
実行されるため、`main` にマージされて初めて有効になります。

## 手動ディスパッチ（`workflow_dispatch`）を持つワークフロー

「Run workflow」ボタンは**必要なものにだけ**付けています。PR とマージで自動的に走る
`ci.yml` は手動起動する用途が無く、失敗した
実行を回し直したいだけなら Actions 画面の **Re-run** で足りるためディスパッチを持ちません。
`lint.yml` / `test.yml` / `build.yml` / `review.yml` は `workflow_call` だけを持ち、単独では起動しません
（`build.yml` は `ci.yml` と `stable-release-healthcheck.yml` から、他は `ci.yml` から呼ばれます）。

| ワークフロー | 手動ディスパッチ | 理由 |
| --- | :---: | --- |
| `stable-release-healthcheck.yml` | あり | 6 時間の次回スケジュールを待たずに stable のずれを直したいとき |
| `ci-debug.yml` | あり（専用） | 手動ディスパッチ**のみ**で起動する調査用ワークフロー |
| `lint.yml` / `test.yml` / `build.yml` / `review.yml` | なし | `ci.yml`（`build.yml` は `stable-release-healthcheck.yml` からも）に呼ばれる（`workflow_call`） |
| `ci.yml` | なし | push / PR で自動的に走る（失敗の回し直しは Re-run） |
| `cleanup-dev-release.yml` | なし | PR のクローズ（`pull_request` の `closed`）専用 |
| `review-draft.yml` | なし | 下書きに戻した・下書きへ push したときに、自動レビューの以前の Approve を取り下げる |
