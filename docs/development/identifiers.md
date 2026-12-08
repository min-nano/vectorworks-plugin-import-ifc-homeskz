# プラグイン識別子

このプラグインを一意に識別する値は次の通りです（出発点にしたネイティブプラグイン
テンプレート `vectorworks-plugin-native-template` のプレースホルダーを、これらへ
置き換えてあります）。フォークして別プラグインを作るときは、同じ箇所を自分の値へ
置き換えます。

**stable（`main` のリリース）と dev（PR のプレリリース）は同じプラグインで、識別子も全て同じです**
（[チャンネルごとの挙動](auto-update/channels.md)）。違いは dev が `VW_DEV_BUILD` 付きでコンパイルされる
（検算と、開発版の更新の流れを含む）ことだけで、入れれば互いに置き換わります。

開発版の識別子を本番のものに揃えたのは、識別子を付け替えない規則（`CLAUDE.md`「命名」）の唯一の例外です
（PR #226）。開発版は実機確認のためのビルドで利用者の図面には置かない前提なので、以前の開発版
（`…Dev` の綴りと UUID）で置いた PIO とワークスペースのコマンドは、新しいビルドでは解決されません。

| 種別 | 値 | 場所 |
| --- | --- | --- |
| プラグイン表示名 | `みんなの IFC 取り込み`（stable も dev も同じ。M23〜M46 は `みんなの構造設計支援`） | `resources/*/Strings/*.vwstrings`（コマンド名の中）、`src/UpdaterFlow.cpp`（ダイアログの文言） |
| バンドル／出力名 | `min-nano-ifc-import`（stable も dev も同じ。M23〜M46 は `min-nano_structure`——インストーラが移行する。[改名（M47）](../dev-notes/milestones/m47-rename-ifc-import.md)） | `CMakeLists.txt`、`src/BuildConfig.h`、`src/UpdaterFlow.cpp`、`resources/` フォルダ名、`scripts/vw-update.sh`、`scripts/vw-update.ps1`、`.github/workflows/build.yml`（`scripts/vw-install.*` は名前を決め打ちせず、アーカイブから読み取ります） |
| CMake のプロジェクト／ターゲット名 | `MinNanoStructure`（stable）・`MinNanoStructureDev`（dev。出力名は同じ）/ `MinNanoStructureCore` | `CMakeLists.txt`、`tests/CMakeLists.txt` |
| バンドル ID（macOS） | `io.github.min-nano.ifc-import`（stable も dev も同じ。M46 までは `io.github.min-nano.structure`） | `CMakeLists.txt` |
| メニューカテゴリ | `みんなの IFC 取り込み`（コマンド名 `IFC (ホームズ君) 取り込み…` / `アップデータを確認 (みんなの IFC 取り込み)`。M42 まであった `実機テストを実行… (みんなの構造設計支援Dev)` は M43 で、M44 まであった `MCP ブリッジを表示… (Dev)` は M45 で削除）。**このプラグインのコマンドは全部このカテゴリに入れる**——`.vwr` の `"category"` ただ 1 つを全メニュー定義が引く | `resources/*/Strings/*.vwstrings` |
| C++ 名前空間・クラス | `HomeskzIfcImport` / `CExtMenuImportIfc` / `CExtMenuCheckUpdate` / `CExtColumnMark` / `CExtShearWall` | `src/Extensions/Ext*.{h,cpp}`、`src/ModuleMain.cpp` |
| VCOM ユニバーサル名 | 取り込み: `CExtMenuImportIfc_HomeskzIfcImport`／更新: `CExtMenuCheckUpdate_MinNanoStructure`／CLI のツールの関数ライブラリ: `CExtCliLibrary_MinNanoStructure`（`src/Extensions/ExtCliLibrary.h`）（stable も dev も同じ）。以前の開発版の `…Dev` の綴りは廃止。M24〜M37 の往復パレット `CExtFeedbackPalette_MinNanoStructure(Dev)`・M25〜M41 の実機テストのメニュー `CExtMenuTest_MinNanoStructure(Dev)`・M24〜M44 の MCP ブリッジのメニュー `CExtMenuMcpBridge_MinNanoStructure(Dev)` とパレット `CExtMcpPalette_MinNanoStructure(Dev)` も廃止（綴りを別の拡張へ使い回さない） | `src/BuildConfig.h` |
| PIO のユニバーサル名 | 柱記号: `HomeskzColumnMark`／耐力壁: `HomeskzShearWall`（stable も dev も同じ。図面に保存された既存オブジェクトの同一性なので変えない）。以前の開発版の `HomeskzColumnMarkDev` / `HomeskzShearWallDev` は廃止（開発版で配置した PIO はその名前のまま残る） | `src/Extensions/ExtColumnMark.h` / `src/Extensions/ExtShearWall.h` |
| CLI のルーチン名 | `MinNanoStructure_IfcSummary`・`MinNanoStructure_ImportIfc`（`src/CliRoutines.h`。Python の `vs` の属性にもなるので Python の識別子。cli は `cli-tools.json` のこの名前で呼ぶので、**改名すると cli から呼べなくなる**。接頭辞はプラグインを改名しても変えない） | `src/CliRoutines.h`・`resources/cli-tools.json` |
| 拡張機能 UUID | コマンド 2 つ（取り込み・更新）＋PIO 2 つ＋CLI の関数ライブラリ 1 つの 5 個（stable も dev も同じ。関数ライブラリは `a0c6ea08-19d2-4ba6-8fea-f1890cc665d5`）。以前の開発版の UUID（取り込み `2368a4b2-0497-4bcc-89f6-fc436736de2b`・更新 `e3be63e5-0d05-42c2-a11f-99fe1a458af0`・柱記号 `5c1f0a76-2d4e-4b93-9a11-7e6c8d240f31`・耐力壁 `8dc146c6-dcac-4c5e-957d-036756b40f88`）と、廃止した拡張の UUID は使い回さない（実機テストのメニューは stable `2a5e90c7-71d6-4f38-bb42-0d18e6c5af39` / dev `6f2c1d84-3b95-4a72-9e10-5c73a8d4b0e6`、MCP ブリッジのメニューは stable `193186a0-c0be-4501-a1ca-3c42530cf667` / dev `1214425c-4e50-41a6-a308-887bf928fe81`、MCP ブリッジのパレットは stable `3e57e0ef-0fc4-4e06-9372-9813f4725575` / dev `1d0d6a0c-2e00-4e6c-897d-4784be3a6a28`） | `src/Extensions/Ext*.cpp`（一意である必要があるため `uuidgen` で再生成） |
| リポジトリ | `min-nano/vectorworks-plugin-import-ifc-homeskz` | `scripts/vw-update.{sh,ps1}` / `scripts/vw-install.{sh,ps1}` の `VW_REPO` 既定値 |

> **名前空間 `HomeskzIfcImport` と取り込みコマンドのユニバーサル名・UUID は、改名後も
> 据え置いています。** ユニバーサル名と UUID は**コマンドの同一性そのもの**で、付け替えると
> 利用者のワークスペースからコマンドが消えます（登録し直しになります）。名前空間は
> 図面にも配布物にも現れない内部の綴りなので、改名の巻き添えで 200 ファイル超を書き換える
> 価値がありません。M47 の改名（`min-nano_structure` → `min-nano-ifc-import`）でも同じ理由で、
> `…_MinNanoStructure` のユニバーサル名・CLI のルーチン名の接頭辞 `MinNanoStructure_`・
> CMake のターゲット名 `MinNanoStructure` を据え置いています。

`.vwstrings` は UTF-16LE（BOM 付き・CRLF 改行）です。編集時はエンコーディングを保持
してください。現在の識別子は次で一覧できます。

```sh
grep -rniE "homeskzifcimport|io\.github\.min-nano|CExtMenuImportIfc|CImportIfcMenu" \
  --exclude-dir=.git .
```
