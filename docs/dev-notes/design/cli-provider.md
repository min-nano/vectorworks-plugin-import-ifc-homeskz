# CLI（vw2026）へ機能を公開する（提供者 `structure`）

[vectorworks-plugin-command-line-interface](https://github.com/min-nano/vectorworks-plugin-command-line-interface)
の `vw2026` から、本プラグインの機能を**ツールとして呼び出せるようにする**ための設計です。cli のプラグインは
`ISDK::CallPluginLibrary` で他のプラグイン（**提供者**）を名前で呼び出し、本プラグインはその最初の提供者
`structure` になります。

```bash
vw2026 call structure.ifc_summary '{"ifc":"/Users/me/house.ifc"}'
vw2026 session start
# {"session":"…"}
vw2026 call --session … structure.import_ifc '{"ifc":"/Users/me/house.ifc"}'
```

**受け渡しの規約の真実は cli 側の
[`docs/plugin/interop.md`](https://github.com/min-nano/vectorworks-plugin-command-line-interface/blob/main/docs/plugin/interop.md)
（提供者の規約）です。** このページは、本プラグインがそれをどう実装するか（殻と本体への割り振り・最初のツール）を
定めます。

## 状態

**未実装（設計のみ）。** 長い文字列（要求は最大 1 MiB、ツールの一覧の応答は通常 255 文字を超える）が
`CallPluginLibrary` でモジュールを跨いで往復するかが SDK リファレンスで確認されていません
（[Findings「Plug-in Interop」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Interop.md)
で実機確認済みなのは短い文字列のみ。255 文字を超える場合の `kCharDynarrayArgType` は【ソース根拠】）。
`CLAUDE.md` の 7 に従い、`Findings/` に反映されてから実装します。それまでに進められるのは、SDK に依存しない
`core/CliTools`（下記）です。

## 決めたこと

| 項目 | 決定 | 理由 |
| --- | --- | --- |
| 公開の手段 | **プラグインライブラリルーチンを 1 つ**（`VwCli_structure`）。要求の JSON のテキストを受け取り、応答の JSON のテキストを返す | cli の規約。ツールを足しても登録（殻）が変わらないので、**ツールの追加・変更は本体の更新だけで済み、再起動を要しない**（殻と本体の分割の目的と一致する） |
| 登録の置き場所 | **殻**（`src/Extensions/ExtCliLibrary.{h,cpp}`。`IExtensionVSFunctions`） | Vectorworks が登録の番地を保持し続けるため、本体（読み込み直す）には置けない（Findings「Plug-in Interop」の「呼ばれる側を C++ で提供する」）。`Initialize()` が `kExtensionVSFunctionsInitFlag_DontOpenResource` を返し、`.vwr` に VLIB リソースを足さない |
| 殻がすること | **取り次ぐだけ。** 要求の文字列を受け取り、`PayloadUse` で本体を確保し、境界の関数 `vw_payload_cli_call` へ渡し、返った文字列を結果に入れる | 殻に実処理を置かない（`CLAUDE.md`「殻と本体」）。ツールの一覧も、引数の検証も、本体が持つ |
| 本体がすること | 要求を読み、`@tools` なら一覧を、ツールの名前ならその実装を呼び、応答の JSON を組み立てる | 要求の読み取り・一覧の組み立て・応答の封筒は SDK に依存しないので `core/CliTools` に置いて無 SDK でテストし、SDK を呼ぶツールの実装は `draw/CliTools` に置く |
| 境界（ABI） | `vw_payload_cli_call(const char* request, const char** out)` を追加し、**`VW_PAYLOAD_ABI_VERSION` を 9 に上げる** | 境界に関数を足したら版を上げる（`CLAUDE.md`「破ってはならない決めごと」）。`out` の寿命は他の文字列と同じく次に本体を呼ぶまでで、殻はその場で複製する |
| 本体を確保できない場合 | **殻が `internal` の応答を返す**（`{"ok":false,"code":"internal","error":"…","detail":{"reason":"payload_unavailable"}}`） | ルーチンは登録されているので、cli からは「提供者は居るが失敗した」と見えるのが正しい。ABI の不一致・本体の欠落は利用者の再インストールで直る |
| 例外 | **境界と殻のルーチンの両方で捕捉する**（本体は `kVwPayloadErrException` で返し、殻は `internal` の応答にする） | 例外を `CallPluginLibrary` の外（cli のモジュールと Vectorworks のフレーム）へ漏らさない（cli の規約「提供者の義務」） |
| 殻の ID | `ExtCliLibrary.{h,cpp}` を `VW_SHELL_INPUTS` に加える（**追加する版の更新だけ再起動が要る**） | 起動時にしか読まれないものだから。以後のツールの追加は本体だけで、再起動を要しない |
| 開発版 | **未決定。** 安定版と開発版を両方有効にすると、同じ名前のルーチンが 2 つ登録される。その挙動は調べていない（PIO のユニバーサル名は同じ理由で分けている。`docs/development/identifiers.md`） | 案: 開発版は `VwCli_structure_dev`（提供者 `structure_dev`）を登録し、cli の提供者の一覧にも加える。PR の実機確認（dev ビルド）を cli から回すために要る |

## 最初のツール

| ツール | 種類 | 引数 | 結果 | 実装 |
| --- | --- | --- | --- | --- |
| `ifc_summary` | read | `ifc`（必須。IFC の絶対パス） | 要素ごとの命令数（`parse/Summary` の `kElements` の表から）と、読み取りの所要 | 解析（Phase 1）だけ。図面に触れないので `core/CliTools` だけで完結し、無 SDK でテストできる。**往復の配管を最初に確かめるツール** |
| `import_ifc` | write | `ifc`（必須）・`settings`（省略可。取り込み設定の上書き。MCP の `vw_run_test` と同じ形） | 完了ダイアログと同じ内容（描画できた数・注意）と診断ログのパス | 前面の図面へ `draw/ImportRun` の `runImportRound` で取り込む。**ダイアログを出さない**（ファイル選択・設定・結果のダイアログは呼ばない。進捗ダイアログの扱いは実装の際に決める）。undo は既存の `draw::ImportUndoScope` が 1 つにまとめて閉じる |

- `import_ifc` は本番の取り込みコマンド（`draw/ImportCommand`）とは別の入口で、両者が共有するのは
  `runImportRound` だけ（実機テストの `draw/Feedback` と同じ関係。`CLAUDE.md`「本番の取り込みコマンドに実機テストを
  書かない」）。cli のツールに実機テストの都合（図面の用意・報告）は入れない。
- 設定の既定は前面の図面から組む（`vw_run_test` がテンプレートから組むのと同じ手順）。
- エラーの区別は cli の規約に従う: 引数の誤り（`ifc` が無い・存在しない）は `invalid_args`、図面が無い・解析や描画の失敗は
  `internal`（`detail` の `reason` で区別する）。

## 実装の手順（SDK リファレンスの反映後）

1. `core/CliTools`（無 SDK）: 要求の読み取り、`@tools` の一覧、`ifc_summary`、応答の封筒。`tests/CliToolsTests.cpp` で
   実 IFC フィクスチャに対して検証する。
2. 境界: `PayloadAbi.h` に `vw_payload_cli_call` を足し、版を 9 に上げる。本体（`payload/PayloadMain.cpp`）が
   `core/CliTools`・`draw/CliTools` へ取り次ぐ。
3. 殻: `Extensions/ExtCliLibrary` で `VwCli_structure` を登録し、`ModuleMain.cpp` から `REGISTER_Extension` する。
   文字列の型は SDK リファレンスの結果に従う。`fParams` の最後の欄を戻り値にする（Findings の【罠】）。
4. 実機確認: cli の `vw2026 tools` に `structure.*` が載ること、`structure.ifc_summary` と `structure.import_ifc` が
   応答すること、起動時に書き出される `VWPluginLibraryRoutines.p` の署名を 1 度確かめる（同【罠】）。
