# MCP ブリッジと実機テストを廃止する（M45）

**ご要望**: MCP サーバの機能を廃止する。関連するコードと文書を削除・修正する。後で
[CLI（`vw2026`）へ機能を公開する設計](https://github.com/min-nano/vectorworks-plugin-import-ifc-homeskz/pull/219)
（`docs/dev-notes/design/cli-provider.md`）を取り込み、外部のプラグインから操作できるように
するので、それに要らない機能は削除してよい。

## 削除したもの

| 何 | どこにあったか | 経緯 |
| --- | --- | --- |
| MCP サーバ（Python） | `scripts/mcp/vw-mcp-server.py`・`.mcp.json`・`tests/vw-mcp-server.test.py`・配布 zip への同梱（`build.yml`）・`.claude/settings.json` の許可 | M24 で追加、M30〜M42 で常駐・占有を追加 |
| ブリッジの殻の側 | メニュー「MCP ブリッジを表示… (Dev)」（`Extensions/ExtMcpMenu`）・パレットと OS のタイマー（`Extensions/ExtMcpPalette`・`resources/common.vwr/html/mcp.html`）・`.vwr` の `mcpTitle` / `mcpHelp`・`BuildConfig.h` のユニバーサル名 | M24 / M30 / M41 |
| ブリッジの本体の側 | スプール（`core/Bridge`）・道具の実装（`draw/McpBridge`）・境界の `vw_payload_mcp_serve` | M24 / M30 / M38 |
| 実機テスト | 1 周の実装（`draw/Feedback`）・自分で保存した図面の記録（`core/FeedbackSession`）・一時ファイルの置き場と片付け（`core/FeedbackScratch`）・報告（`parse/Feedback`）・`DrawCounts::existingLayers`（報告の「図面の状態:」にしか使っていなかった） | M23 / M25 / M39〜M43 |
| MCP から要求する更新と再起動 | `RemoteDevUpdate` / `RemoteDevUpdateWith` / `RequestRestart`・`NoSuchDevBranchMessage`・殻の `PayloadInUse` | M38 |
| PR の状態の問い合わせ | 同梱スクリプトの `q-pr-state`（`scripts/vw-update.{sh,ps1}`。実機テストの一時ファイルの片付けだけが使っていた） | M39 |
| 文書 | `docs/user-guide/mcp-bridge.md`・`docs/development/mcp-bridge.md`・`docs/development/live-test/`・`docs/development/testing/mcp-server.md` | — |

境界の関数が 1 つ減ったので `VW_PAYLOAD_ABI_VERSION` を 9 に上げた。殻が変わるので、
**このビルドを入れたら Vectorworks の再起動が要る**。廃止したメニューとパレットのユニバーサル名・
UUID は使い回さない（[プラグイン識別子](../../development/identifiers.md)）。

## 残したもの（CLI の提供者が使う）

CLI の設計（`docs/dev-notes/design/cli-provider.md`）の `import_ifc` は「ダイアログを出さずに、渡された条件で
前面の図面へ取り込む」入口で、実機テストと同じ部品を使う。それらは残した。

| 残したもの | 何のためか |
| --- | --- |
| `draw/ImportRun` の `runImportRound`（`prologue` の引数を含む） | 取り込みの入口どうしが共有する唯一の部品 |
| `draw::presetImportSettings` / `core::presetImportOptions` | 設定の既定を前面の図面から組む |
| `core/Json` | 要求と応答の器 |
| `core::applyImportSettings`（`core/ImportSettings`） | `import_ifc` の `settings`。M43 の `core::applyTestSettings` を名前だけ変えて `core/FeedbackSession` から移した。形（`symbols` / `title_block` / `dimension` / `merge_levels` / `skip_sections` / `rafter`）は変えていない |
| `parse::elementRows`（`parse/Summary`） | `ifc_summary` が要素ごとの命令数を値で返す |

**境界の `VwPayloadHost::runBundledScript`（`draw/HostServices`）も形を変えずに残した。**
利用箇所は無くなった（M39〜M44 は `q-pr-state` の問い合わせだけが使っていた）が、取り除くと
境界の構造体の形が変わり、`PayloadHostHolder` とその回帰テストまで書き直すことになる。
要らないと決まった時点で、別の変更として取り除く。

## 実機確認のしかた

MCP ブリッジが無くなったので、実機での確認は**人が本番の取り込みを実行して**行う
（[実機確認の作法](../live-verification.md)）。診断ログは完了ダイアログの「ログをコピー」で
チャットへ貼る。CLI の提供者を実装したら、`vw2026 call structure.import_ifc` から
取り込みを起こせるようになる。
