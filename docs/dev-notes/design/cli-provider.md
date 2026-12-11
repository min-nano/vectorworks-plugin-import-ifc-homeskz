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

**実装済み・実機確認待ち**（PR #219）。根拠とする調査（型ごとの受け渡し・名前と scope・登録されたシグネチャの読み取り）は
[SDK リファレンス #335](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/335)・
[#338](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/338)・
[#339](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/339) で判明し、
[Findings「Plug-in Interop」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Interop.md) に反映されました
（mac の Vectorworks 2025・2026 と Windows の 2025 で同じ結果。Windows の 2026 も同じとする）。

| 部分 | 置き場所 |
| --- | --- |
| ツールの表（ツール名・ルーチン名・引数の名前と型）と成否の JSON | `src/CliRoutines.h`（殻と本体が共有。SDK にも core にも依存しない） |
| 配布 zip に入れる記述 | `resources/cli-tools.json`（梱包で zip の直下へ。表との一致は `tests/CliToolsTests.cpp`） |
| ルーチンの登録と取り次ぎ（殻） | `src/Extensions/ExtCliLibrary.{h,cpp}`（`ModuleMain.cpp` が登録する） |
| 境界 | `src/PayloadAbi.h` の `vw_payload_cli_ifc_summary`・`vw_payload_cli_import_ifc`（ABI 10） |
| `ifc_summary` の全体と `import_ifc` の引数の検証・成否（SDK 非依存） | `src/parse/CliTools.{h,cpp}` |
| `import_ifc` の入口（前面の図面へダイアログなしで取り込む） | `src/draw/CliImport.{h,cpp}` |

cli は**インストールの記録（`vw2026-install.json`・`vw2025-install.json`）と `cli-tools.json` の両方がある**フォルダのみを
提供者とします。**`vw2026 install` で入れれば記録が置かれる**ので、そのままツールを呼べます
（[cli で入れる](../../development/auto-update/cli-install.md)。cli の issue #135）。自前のインストーラで入れたものには記録が
無いので、実機での確認のために記録を手で置きます（[実機での確認](#実機での確認)。手で置く空の記録は、自前のアップデータを
止めない）。

## 決めたこと

| 項目 | 決定 | 理由 |
| --- | --- | --- |
| 登録の置き場所 | **殻**（`src/Extensions/ExtCliLibrary.{h,cpp}`。`IExtensionVSFunctions`。`Initialize()` は `kExtensionVSFunctionsInitFlag_DontOpenResource` を返す） | Vectorworks が登録の番地を保持し続けるため、本体（読み込み直す）には置けない（[Findings「Plug-in Interop」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Interop.md)「呼ばれる側を C++ で提供する」） |
| ルーチンの単位 | **ツールごとに 1 つ** | cli の規約は位置引数を型付きで受け渡す。ツールごとに引数の型が違うので、ツールごとに登録する |
| ルーチンの登録 | **`fScope` は `kVLIBScopeUniversal`、名前は `MinNanoStructure_<ツール>`**（`MinNanoStructure_IfcSummary`・`MinNanoStructure_ImportIfc`） | `kVLIBScopeSDKOnly` のルーチンは Vectorworks 2025 では `CallPluginLibrary` から呼べない。Universal の名前は Python の `vs` の属性になるので、Python の識別子（ASCII の英数字と `_`）とし、接頭辞で他のプラグイン・内蔵の関数と重ならないようにする（[Findings「Plug-in Interop」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Interop.md)「呼べるかは提供側の `scope` 次第」「名前と scope の決め方」）。接頭辞はプラグインを改名しても変えない（名前空間 `HomeskzIfcImport` と同じく内部の綴り） |
| VectorScript・Python からの呼び出し | **拒まないが、cli と同じ規約で応答する** | Universal のルーチンは `vs.MinNanoStructure_ImportIfc(…)` でも呼べる。Vectorworks は引数の型を照合しないので、殻は**各引数の `argType` を確かめてから読み**、異なれば読まずに成否の出力へ `internal`（`reason: argument_type`）を書く。出力の欄は読まない（呼び出し元が初期化しないことがある） |
| 殻がすること | **取り次ぐだけ。** 位置引数を C の値（文字列は UTF-8）にして、`PayloadUse` で確保した本体の境界の関数へ渡し、返った値を出力へ書き戻す。ツールの表は `src/CliRoutines.h` から読み、SDK の定数との一致は `static_assert` で確かめる | 殻に実処理を置かない（`CLAUDE.md`「殻と本体」）。引数の意味の検証とツールの実装は本体が持つ。殻は `MinNanoStructureCore` をリンクしないので、殻と本体が共有するもの（表・成否の JSON）はヘッダだけで完結させる |
| 戻り値 | **持たない**（`fHasReturnValue = false`）。成否も結果も出力で返す | 戻り値の型を `fParams` の最後の欄で伝える約束（Findings の【罠】）を要らなくする。cli の記述でも `return` を省ける |
| 境界（ABI） | ツールごとの関数（`vw_payload_cli_ifc_summary`・`vw_payload_cli_import_ifc`）を追加し、**`VW_PAYLOAD_ABI_VERSION` を 10 に上げた**。**呼べたかは戻り値、ツールが成功したかは成否の JSON**（ツールの失敗は戻り値を `kVwPayloadOk` のまま成否で返す） | 境界に関数を足したら版を上げる（`CLAUDE.md`「破ってはならない決めごと」）。返る文字列の寿命は他と同じく次に本体を呼ぶまでで、殻はその場で複製する。殻が本体を呼べなかったときは、成否に `internal`（`payload_error`）を書く |
| 成否 | **全てのツールに成否の出力（`status`、`kStringVarArgType`）を付ける** | 引数の誤り（`invalid_args`）と、図面が無い・解析や描画の失敗（`internal`）を `detail` の `reason` で区別して返せる |
| 本体を確保できない場合 | **殻が成否の出力に `internal`（`reason: payload_unavailable`）を書く** | ルーチンは登録されているので、cli からは「呼べたが失敗した」と見えるのが正しい |
| 進捗ダイアログ | **開かない**（`runImportRound` に `core::NullProgressReporter` を渡す形を足した） | 進捗ダイアログは 1 件ごとにイベントを処理させる（yield）ので、cli の受付処理（OS タイマーの周期処理）の中で開くと、その間に別の要求を処理しうる。cli の規約も、人が見ていない前提でダイアログを表示しないことを求める。代わりに、取り込みの間 Vectorworks は応答しない（大きな IFC では 1 分を超える。呼び出し元は `--timeout` を長くする） |
| 例外 | **境界と殻のルーチンの両方で捕捉する**（本体の境界が成否の JSON（`internal`・`exception`）にして返す。`parse/CliTools` は捕捉しない。その変換もできなければ本体は `kVwPayloadErrException` を返し、殻が成否の出力に `internal`（`payload_error`）を書く） | 例外を `CallPluginLibrary` の外へ漏らさない（cli の規約「提供者の義務」） |
| 殻の ID | `ExtCliLibrary.{h,cpp}` を `VW_SHELL_INPUTS` に加える | 起動時にしか読まれないものだから。**ツールを足すと殻が変わり、再起動が要る**（ツールごとにルーチンを登録するため）。ただし `vw2026 install` による更新はいずれにしても Vectorworks の終了を伴う |
| `cli-tools.json` | **リポジトリの `resources/cli-tools.json` に置き、梱包で zip の直下に入れる**。殻の登録の表と一致することをテストで確かめる | cli は呼ぶ前に登録と記述を照合し、一致しなければ呼ばない（ツールが常に `provider_mismatch` で失敗する）。食い違いを実機で初めて知ることにならないよう、提供者の側で一致を保証する |
| 開発版 | **ルーチンの名前を分けない** | 本番と開発版は同じ名前・同じフォルダの 1 つのプラグインで、同時に有効にならない（PR #226。前提）。同じ名前のルーチンが 2 つ登録されると先に登録された方が警告なしに呼ばれ、cli はその場合に呼ばない（Findings「Plug-in Interop」「名前と scope の決め方」）ので、2 つを同時に有効にする構成は作らない |

## 最初のツール

| ツール | 種類 | 引数 | 出力・戻り値 | 実装 |
| --- | --- | --- | --- | --- |
| `ifc_summary` | read | `ifc`（`kStringArgType`。IFC の絶対パス） | `summary`（`kStringVarArgType`。`{"entities":…,"commands":…,"elements":[{"label","unit","commands"}…]}`）・`status` | 解析（Phase 1）だけ。図面に触れないので `parse/CliTools` だけで完結し、無 SDK でテストできる。**受け渡しの仕組みを最初に確かめるツール** |
| `import_ifc` | write | `ifc`（`kStringArgType`）・`settings`（`kStringArgType`。取り込み設定の上書きの JSON の文字列。省略は `{}`） | `drawn`（`kLongVarArgType`。描画できた数の合計）・`log`（`kStringVarArgType`。診断ログのパス）・`status` | 前面の図面へ `draw/ImportRun` の `runImportRound` で取り込む（`draw/CliImport`）。**ダイアログを 1 枚も出さない**（ファイル選択・設定・軸組図の選択・結果・進捗のいずれも）。undo は既存の `draw::ImportUndoScope` が 1 つにまとめて閉じる |

- 入れ子の結果（要素ごとの数・設定）は、cli の型に入れ子が無いので JSON の文字列で受け渡す。
- `import_ifc` は本番の取り込みコマンド（`draw/ImportCommand`）とは別の入口で、両者が共有するのは
  `runImportRound` だけ（`CLAUDE.md`「本番の取り込みコマンドにほかの入口の都合を書かない」）。図面を開く・作るのは
  呼び出し元の責任とし、ツールは前面の図面へ取り込むだけにする。
- 設定の既定は前面の図面から組む（`draw::presetImportSettings`。設定ダイアログが初めて開くときの初期値と同じで、
  この起動中に人が選んだ値は使わない）。`settings` はその上に当てる（`core::applyImportSettings`。書ける項目は
  `symbols`・`title_block`・`dimension`・`merge_levels`・`skip_sections`・`rafter`）。軸組図にする通りを選ぶダイアログの
  代わりが `skip_sections` で、省略すれば全ての通りを描画する。
- `drawn` は描画できた数で、命令の一部を描画できなくても成功とする（内訳と理由は `log` の診断ログにある）。
- 成否の `reason`:

  | `code` | `reason` | 場合 |
  | --- | --- | --- |
  | `invalid_args` | `ifc_missing` | `ifc` が空・開けない |
  | `invalid_args` | `ifc_unreadable` | IFC として読めない（`ifc_summary`） |
  | `invalid_args` | `settings_unreadable` | `settings` を JSON として読めない |
  | `invalid_args` | `settings_invalid` | `settings` がオブジェクトでない・知らない項目・読めない値 |
  | `internal` | `no_document` | 図面が 1 つも開いていない（`GetOpenFilesList` の件数で判定する） |
  | `internal` | `invalid_document` | 命令セットの検証で不合格（何も描画していない） |
  | `internal` | `import_failed`・`exception` | 取り込み・解析が例外で中断した |
  | `internal` | `argument_type` | 引数の `argType` が登録と違う（VectorScript・Python から誤った型で呼ばれた） |
  | `internal` | `payload_unavailable`・`payload_error` | 殻が本体を読み込めない・呼べない |

## 実機での確認

PR のプレリリース（dev ビルド）を「アップデータを確認」で入れると、**殻が変わるので Vectorworks の再起動を求められます**
（ルーチンの登録は殻にある）。cli の PR #158 のプレリリース（`ProviderLink` の実装）を `vw2026 install` で入れておきます。

1. 自前のインストーラで入れた場合は、インストールの記録を手で置く（`vw2026 install` で入れた場合は不要。内容は読まれないが、
   `vw2026 uninstall` がこのフォルダを消さないよう、記録の形を持たない `{}` にする）。

   ```bash
   echo '{}' > "$HOME/Library/Application Support/Vectorworks/2026/Plug-Ins/min-nano-ifc-import/vw2026-install.json"
   vw2026 tools
   # {"tools":[…,{"name":"min-nano-ifc-import.ifc_summary",…},{"name":"min-nano-ifc-import.import_ifc",…}],
   #  "providers":[{"name":"min-nano-ifc-import","state":"listed"}]}
   ```

   Windows は `%APPDATA%\Nemetschek\Vectorworks\2026\Plug-Ins\min-nano-ifc-import\vw2026-install.json`。
   本プラグインを更新するとフォルダごと置き換わるので、そのたびに置き直す。
2. 図面に触れないツールを呼ぶ（占有は要らない）。

   ```bash
   vw2026 call min-nano-ifc-import.ifc_summary '{"ifc":"/path/to/tests/fixtures/伏図次郎【2階】.ifc"}'
   # {"out":{"summary":"{\"entities\":…,\"commands\":…,\"elements\":[…]}"}}
   vw2026 call min-nano-ifc-import.ifc_summary '{"ifc":"/no/such.ifc"}'
   # 終了コード 22。{"code":"invalid_args",…,"detail":{"reason":"ifc_missing"}}
   ```

3. 図面へ取り込む（`tests/fixtures/Default_2026.sta` から新規の図面を開いておく。大きな IFC は 1 分を超えるので
   `--timeout` を長くする）。

   ```bash
   vw2026 session start
   # {"session":"…"}
   vw2026 call --session … --timeout 300 min-nano-ifc-import.import_ifc '{"ifc":"/path/to/伏図次郎【2階】.ifc"}'
   # {"out":{"drawn":…,"log":"…/min-nano-ifc-import.log"}}
   vw2026 session end --session …
   ```

   - ダイアログが 1 枚も表示されないこと。描画の結果がメニューから同じ IFC・既定の設定で取り込んだものと同じであること。
   - 「取り消し」1 回で取り込みの前に戻ること。
   - `settings` を誤る（`'{"ifc":"…","settings":"{\"symbol\":{}}"}'`）と `invalid_args`（`settings_invalid`）で、図面が変わらないこと。
   - 図面を全て閉じて呼ぶと `internal`（`no_document`）。
4. 起動時に Plug-ins の直下へ書き出される `VWPluginLibraryRoutines.p` の `MinNanoStructure_IfcSummary`・
   `MinNanoStructure_ImportIfc` の署名が表の通りであること（Findings の【罠】）。Python のスクリプト（スクリプトパレットの
   `import vs` だけのもの）がエラーなく走ること（名前が `vs` の属性として正しいこと）。

