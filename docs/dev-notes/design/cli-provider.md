# CLI（vw2026）へ機能を公開する

[vectorworks-plugin-command-line-interface](https://github.com/min-nano/vectorworks-plugin-command-line-interface)
の `vw2026` から、本プラグインの機能を**ツールとして呼び出せるようにする**ための設計です。cli のプラグインは
`ISDK::CallPluginLibrary` で他のプラグイン（**提供者**）のプラグインライブラリルーチンを名前で呼び出し、本プラグインは
その最初の提供者になります。

```bash
vw2026 tools
# {"tools":[…,{"name":"<フォルダ名>.ifc_summary",…},{"name":"<フォルダ名>.import_ifc",…}],"providers":[…]}
vw2026 session start
# {"session":"…"}
vw2026 call --session … <フォルダ名>.import_ifc '{"ifc":"/Users/me/house.ifc"}'
# {"return":true,"out":{…}}
```

**規約の真実は cli 側の
[`docs/plugin/interop.md`](https://github.com/min-nano/vectorworks-plugin-command-line-interface/blob/main/docs/plugin/interop.md)
（提供者の規約）です。** 要点は次の通りで、このページは本プラグインがそれをどう実装するかを定めます。

- 提供者は、ルーチンを **`kVLIBScopeUniversal`**、名前を **`<接頭辞>_<名前>`**（ASCII の英数字と `_`）で登録し、
  そのシグネチャ（ルーチン名・引数と戻り値の型）を **配布 zip の直下の `cli-tools.json`** に書く。
- cli は呼ぶたびに Vectorworks に登録されたシグネチャを読み、`cli-tools.json` の記述と一致する場合のみ呼ぶ
  （同じ名前のルーチンが 2 つ以上登録されていれば呼ばない）。
- 値は換算されずに渡る。長さは mm、角度は度で受け取り、返す。
- cli は `vw2026 install` でインストールされたフォルダの `cli-tools.json` を読み、ツールを
  **`<フォルダの名前>.<name>`** で掲載する。フォルダの名前はレジストリの名前で、提供者は選べない。
- 引数は JSON のキーを `params` の名前で位置引数に並べ、戻り値は `return`、出力引数は `out` に載る。
- 文字列の出力の 1 つを成否（`"role":"status"`）にすると、そこへ書いた `{"ok":false,"code":…,"error":…}` が
  そのまま呼び出し元への失敗になる。

## 状態

**未実装（設計のみ）。** 根拠とする調査（型ごとの受け渡し・名前と scope・登録されたシグネチャの読み取り）は
[SDK リファレンス #335](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/335) で判明し、
[Findings「Plug-in Interop」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Interop.md) に反映されました（Vectorworks 2025 / mac。2026 と Windows は
[#338](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/338) で確認中）。殻のルーチンの登録の仕方は
それに従って決めました（下記）。SDK に依存しない `core/CliTools` から進められます。

本プラグインはまだ `vw2026 install` で配布していません（独自のインストーラとアップデータを持つ）。cli は
`vw2026 install` でインストールしたプラグインのみを提供者とするので、**既定のレジストリへの掲載と配布方法の移行**
（cli の issue #135）が前提になります。

## 決めたこと

| 項目 | 決定 | 理由 |
| --- | --- | --- |
| 登録の置き場所 | **殻**（`src/Extensions/ExtCliLibrary.{h,cpp}`。`IExtensionVSFunctions`。`Initialize()` は `kExtensionVSFunctionsInitFlag_DontOpenResource` を返す） | Vectorworks が登録の番地を保持し続けるため、本体（読み込み直す）には置けない（[Findings「Plug-in Interop」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Interop.md)「呼ばれる側を C++ で提供する」） |
| ルーチンの単位 | **ツールごとに 1 つ** | cli の規約は位置引数を型付きで受け渡す。ツールごとに引数の型が違うので、ツールごとに登録する |
| ルーチンの登録 | **`fScope` は `kVLIBScopeUniversal`、名前は `MinNanoStructure_<ツール>`**（`MinNanoStructure_IfcSummary`・`MinNanoStructure_ImportIfc`） | `kVLIBScopeSDKOnly` のルーチンは Vectorworks 2025 では `CallPluginLibrary` から呼べない。Universal の名前は Python の `vs` の属性になるので、Python の識別子（ASCII の英数字と `_`）とし、接頭辞で他のプラグイン・内蔵の関数と重ならないようにする（[Findings「Plug-in Interop」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Interop.md)「呼べるかは提供側の `scope` 次第」「名前と scope の決め方」）。接頭辞はプラグインを改名しても変えない（名前空間 `HomeskzIfcImport` と同じく内部の綴り） |
| VectorScript・Python からの呼び出し | **拒まないが、cli と同じ規約で応答する** | Universal のルーチンは `vs.MinNanoStructure_ImportIfc(…)` でも呼べる。Vectorworks は引数の型を照合しないので、殻は**各引数の `argType` を確かめてから読み**、異なれば読まずに成否の出力へ `internal`（`reason: argument_type`）を書く。出力の欄は読まない（呼び出し元が初期化しないことがある） |
| 殻がすること | **取り次ぐだけ。** 位置引数を C の値（文字列は UTF-8）にして、`PayloadUse` で確保した本体の境界の関数へ渡し、返った値を出力と戻り値へ書き戻す | 殻に実処理を置かない（`CLAUDE.md`「殻と本体」）。引数の意味の検証とツールの実装は本体が持つ |
| 境界（ABI） | ツールごとの関数（`vw_payload_cli_ifc_summary` など）を追加し、**`VW_PAYLOAD_ABI_VERSION` を上げる** | 境界に関数を足したら版を上げる（`CLAUDE.md`「破ってはならない決めごと」）。返る文字列の寿命は他と同じく次に本体を呼ぶまでで、殻はその場で複製する |
| 成否 | **全てのツールに成否の出力（`status`、`kStringVarArgType`）を付ける** | 引数の誤り（`invalid_args`）と、図面が無い・解析や描画の失敗（`internal`）を `detail` の `reason` で区別して返せる |
| 本体を確保できない場合 | **殻が成否の出力に `internal`（`reason: payload_unavailable`）を書く** | ルーチンは登録されているので、cli からは「呼べたが失敗した」と見えるのが正しい |
| 例外 | **境界と殻のルーチンの両方で捕捉する**（本体は `kVwPayloadErrException` で返し、殻は成否の出力に `internal` を書く） | 例外を `CallPluginLibrary` の外へ漏らさない（cli の規約「提供者の義務」） |
| 殻の ID | `ExtCliLibrary.{h,cpp}` を `VW_SHELL_INPUTS` に加える | 起動時にしか読まれないものだから。**ツールを足すと殻が変わり、再起動が要る**（ツールごとにルーチンを登録するため）。ただし `vw2026 install` による更新はいずれにしても Vectorworks の終了を伴う |
| `cli-tools.json` | **リポジトリの `resources/cli-tools.json` に置き、梱包で zip の直下に入れる**。殻の登録の表と一致することをテストで確かめる | cli は呼ぶ前に登録と記述を照合し、一致しなければ呼ばない（ツールが常に `provider_mismatch` で失敗する）。食い違いを実機で初めて知ることにならないよう、提供者の側で一致を保証する |
| 開発版 | **ルーチンの名前を分けない** | 本番と開発版は同じ名前・同じフォルダの 1 つのプラグインで、同時に有効にならない（PR #226。前提）。同じ名前のルーチンが 2 つ登録されると先に登録された方が警告なしに呼ばれ、cli はその場合に呼ばない（Findings「Plug-in Interop」「名前と scope の決め方」）ので、2 つを同時に有効にする構成は作らない |

## 最初のツール

| ツール | 種類 | 引数 | 出力・戻り値 | 実装 |
| --- | --- | --- | --- | --- |
| `ifc_summary` | read | `ifc`（`kStringArgType`。IFC の絶対パス） | `summary`（`kStringVarArgType`。要素ごとの命令数の JSON）・`status` | 解析（Phase 1）だけ。図面に触れないので `core/CliTools` だけで完結し、無 SDK でテストできる。**受け渡しの仕組みを最初に確かめるツール** |
| `import_ifc` | write | `ifc`（`kStringArgType`）・`settings`（`kStringArgType`。取り込み設定の上書きの JSON。省略は `{}`） | `drawn`（`kLongVarArgType`。描画した部材の数）・`log`（`kStringVarArgType`。診断ログのパス）・`status` | 前面の図面へ `draw/ImportRun` の `runImportRound` で取り込む。**ダイアログを出さない**（ファイル選択・設定・結果のダイアログは呼ばない。進捗ダイアログの扱いは実装の際に決める）。undo は既存の `draw::ImportUndoScope` が 1 つにまとめて閉じる |

- 入れ子の結果（要素ごとの数・設定）は、cli の型に入れ子が無いので JSON の文字列で受け渡す。
- `import_ifc` は本番の取り込みコマンド（`draw/ImportCommand`）とは別の入口で、両者が共有するのは
  `runImportRound` だけ（実機テストの `draw/Feedback` と同じ関係。`CLAUDE.md`「本番の取り込みコマンドに実機テストを
  書かない」）。cli のツールに実機テストの都合（図面の用意・報告）は入れない。
- 設定の既定は前面の図面から組む（`vw_run_test` がテンプレートから組むのと同じ手順）。
- 引数の誤り（`ifc` が無い・存在しない・`settings` を読めない）は `invalid_args`、図面が無い・解析や描画の失敗は
  `internal`（`detail` の `reason` で区別する）。

## 実装の手順

1. `core/CliTools`（無 SDK）: `ifc_summary` の実装と、成否の JSON の組み立て。`tests/CliToolsTests.cpp` で実 IFC
   フィクスチャに対して検証する。
2. 境界: `PayloadAbi.h` にツールごとの関数を足し、版を上げる。本体（`payload/PayloadMain.cpp`）が `core/CliTools`・
   `draw/CliTools` へ取り次ぐ。
3. 殻: `Extensions/ExtCliLibrary` でルーチンを `kVLIBScopeUniversal` で登録し、`ModuleMain.cpp` から
   `REGISTER_Extension` する。`fParams` の最後の欄を戻り値にする（Findings の【罠】）。`Execute` の添字の範囲と、
   各引数の `argType` を確かめてから読む。
4. `resources/cli-tools.json` と、登録の表との一致のテスト。CI の梱包で zip の直下に入れる。
5. 実機確認: `vw2026 tools` に載ること、2 つのツールが応答すること、起動時に書き出される
   `VWPluginLibraryRoutines.p` の署名を 1 度確かめる（同【罠】）。Python のスクリプト（例えば Vectorworks の
   スクリプトパレット）がエラーなく走ること（名前が `vs` の属性として正しいこと）。
