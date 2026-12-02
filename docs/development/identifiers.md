# プラグイン識別子

このプラグインを一意に識別する値は次の通りです（出発点にしたネイティブプラグイン
テンプレート `vectorworks-plugin-native-template` のプレースホルダーを、これらへ
置き換えてあります）。フォークして別プラグインを作るときは、同じ箇所を自分の値へ
置き換えます。

**stable（`main` のリリース）と dev（PR のプレリリース）は同じプラグインで、識別子も全て同じです**
（[チャンネルごとの挙動](auto-update/channels.md)）。違いは dev が `VW_DEV_BUILD` 付きでコンパイルされる
（MCP ブリッジ・検算を含む）ことだけで、入れれば互いに置き換わります。

| 種別 | 値 | 場所 |
| --- | --- | --- |
| プラグイン表示名 | `みんなの構造設計支援`（stable も dev も同じ） | `resources/*/Strings/*.vwstrings`（コマンド名の中）、`src/UpdaterFlow.cpp`（ダイアログの文言）、`src/Extensions/ExtMcpPalette.cpp`（パレットの題）、`src/draw/Feedback.cpp`（実機テストの結果の題） |
| バンドル／出力名 | `min-nano_structure`（stable も dev も同じ） | `CMakeLists.txt`、`src/BuildConfig.h`、`src/UpdaterFlow.cpp`、`resources/` フォルダ名、`scripts/vw-update.sh`、`scripts/vw-update.ps1`、`scripts/mcp/vw-mcp-server.py`（既定のプラグイン名）、`.github/workflows/build.yml`（`scripts/vw-install.*` は名前を決め打ちせず、アーカイブから読み取ります） |
| CMake のプロジェクト／ターゲット名 | `MinNanoStructure`（stable）・`MinNanoStructureDev`（dev。出力名は同じ）/ `MinNanoStructureCore` | `CMakeLists.txt`、`tests/CMakeLists.txt` |
| バンドル ID（macOS） | `io.github.min-nano.structure`（stable も dev も同じ） | `CMakeLists.txt` |
| メニューカテゴリ | `みんなの構造設計支援`（コマンド名 `IFC (ホームズ君) 取り込み…` / `アップデータを確認 (みんなの構造設計支援)` / `MCP ブリッジを表示…`。最後の 1 つは dev だけに出る。M42 まであった `実機テストを実行… (みんなの構造設計支援Dev)` は M43 で削除）。**このプラグインのコマンドは全部このカテゴリに入れる**——`.vwr` の `"category"` ただ 1 つを全メニュー定義が引く | `resources/*/Strings/*.vwstrings` |
| C++ 名前空間・クラス | `HomeskzIfcImport` / `CExtMenuImportIfc` / `CExtMenuCheckUpdate` / `CExtMenuMcpBridge` / `CExtMcpPalette` / `CExtColumnMark` / `CExtShearWall` | `src/Extensions/Ext*.{h,cpp}`、`src/ModuleMain.cpp` |
| VCOM ユニバーサル名 | 取り込み: `CExtMenuImportIfc_HomeskzIfcImport`／更新: `CExtMenuCheckUpdate_MinNanoStructure`／MCP: `CExtMenuMcpBridge_MinNanoStructure`／MCP パレット: `CExtMcpPalette_MinNanoStructure`（stable も dev も同じ。MCP の 2 つは登録が dev だけ。M38）。以前の開発版の `…Dev` の綴りは廃止（使い回さない）。M24〜M37 の往復パレット `CExtFeedbackPalette_MinNanoStructure(Dev)` と M25〜M41 の実機テストのメニュー `CExtMenuTest_MinNanoStructure(Dev)` は廃止（綴りを別の拡張へ使い回さない） | `src/BuildConfig.h` |
| PIO のユニバーサル名 | 柱記号: `HomeskzColumnMark`／耐力壁: `HomeskzShearWall`（stable も dev も同じ。図面に保存された既存オブジェクトの同一性なので変えない）。以前の開発版の `HomeskzColumnMarkDev` / `HomeskzShearWallDev` は廃止（開発版で配置した PIO はその名前のまま残る） | `src/Extensions/ExtColumnMark.h` / `src/Extensions/ExtShearWall.h` |
| 拡張機能 UUID | コマンド 3 つ（取り込み・更新・MCP）＋PIO 2 つ＋MCP パレットの 6 個（stable も dev も同じ）。以前の開発版の UUID と、廃止した往復パレット・実機テストのメニューの UUID は使い回さない（実機テストのメニューは stable `2a5e90c7-71d6-4f38-bb42-0d18e6c5af39` / dev `6f2c1d84-3b95-4a72-9e10-5c73a8d4b0e6`） | `src/Extensions/Ext*.cpp`（一意である必要があるため `uuidgen` で再生成） |
| リポジトリ | `min-nano/vectorworks-plugin-import-ifc-homeskz` | `scripts/vw-update.{sh,ps1}` / `scripts/vw-install.{sh,ps1}` の `VW_REPO` 既定値 |

> **名前空間 `HomeskzIfcImport` と取り込みコマンドのユニバーサル名・UUID は、改名後も
> 据え置いています。** ユニバーサル名と UUID は**コマンドの同一性そのもの**で、付け替えると
> 利用者のワークスペースからコマンドが消えます（登録し直しになります）。名前空間は
> 図面にも配布物にも現れない内部の綴りなので、改名の巻き添えで 200 ファイル超を書き換える
> 価値がありません。

`.vwstrings` は UTF-16LE（BOM 付き・CRLF 改行）です。編集時はエンコーディングを保持
してください。現在の識別子は次で一覧できます。

```sh
grep -rniE "homeskzifcimport|io\.github\.min-nano|CExtMenuImportIfc|CImportIfcMenu" \
  --exclude-dir=.git .
```
