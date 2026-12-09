# みんなの IFC 取り込み（Vectorworks 2025・2026 プラグイン）

**ホームズ君構造EX 対応**の、木造軸組の構造 IFC を Vectorworks の図面へ取り込む
Vectorworks 2025・2026 用のネイティブプラグイン（C++ SDK 製）です。リポジトリ名
（`vectorworks-plugin-import-ifc-homeskz`）はこの機能を表したもので、プラグインの
ファイル名・フォルダ名は `min-nano-ifc-import`、Vectorworks での表示名は「みんなの IFC 取り込み」です。

インストールは、リリースに置いてあるインストーラで行います（[インストール](docs/user-guide/install.md#インストーラで入れる通常の手順)）。

> 「ホームズ君」「ホームズ君構造EX」は株式会社インテグラルの商標または登録商標です。
> 本ツールは同社とは関係のない非公式のツールで、同社が提供・保証するものではありません。

含まれているものは次のとおりです。

| 何 | どこから |
| --- | --- |
| **IFC (ホームズ君) 取り込み…** — ホームズ君構造EX の IFC を Vectorworks のネイティブオブジェクトへ変換して配置するコマンド | メニュー |
| **アップデータを確認 (みんなの IFC 取り込み)** — 新しいビルドが出ていないか確かめ、あれば入れ替えるコマンド | メニュー |
| **柱記号** / **耐力壁** — 取り込みで配置される 2 つのプラグインオブジェクト（PIO） | 図面上のオブジェクト |

## IFC (ホームズ君) 取り込み

**ホームズ君構造EX** が出力する木造軸組工法建築物の IFC ファイル（IFC2x3 Coordination
View 2.0）を読み込み、Vectorworks 2026 の**ネイティブオブジェクト**（ストーリ・構造材・壁・
スラブ・屋根面・シンボル・ビューポート）へ変換して図面に配置します。

メニューコマンドを 1 回実行するだけで、

- 階（ストーリ）とデザインレイヤ、通り芯、
- 基礎（立上り・底盤・人通口・地中梁）、床、横架材、柱、屋根組（垂木・野地板）、
- アンカーボルト・床束・火打・仕口・継手のシンボル、柱・小屋束の記号、耐力壁（筋かい・面材）、
- **伏図**（基礎伏図・横架材の高さごとの柱梁伏図・母屋伏図・横架材の高さごとの柱壁伏図）と**軸組図**のシート

までが一度に作成されます。取り込んだものは編集可能なネイティブオブジェクトなので、
そのまま Vectorworks 上で修正・出図できます。

**macOS と Windows の両方**に対応します（Vectorworks 2025・2026 が対応する 2 プラットフォーム）。

## 使い方とドキュメント

利用者向けの説明は、トピックごとに [`docs/user-guide/`](docs/user-guide/) に分けてあります。

| ページ | 中身 |
| --- | --- |
| [取り込むもの](docs/user-guide/import-contents.md) | IFC 側の要素と図面にできるものの対応・配置先レイヤ・できあがる図面の構造（レイヤ・クラス・構造材の端点・シートレイヤ・縮尺・図面枠・寸法） |
| [使い方](docs/user-guide/usage.md) | 1. 図面側で用意しておくもの／2. 実行する（設定ダイアログ・軸組図にする通り）／3. 取り消す／4. うまくいかないとき／5. 困ったときは（ログをコピーして貼る） |
| [インストール](docs/user-guide/install.md) | インストーラでの入れ方・未署名のプラグインの有効化・stable と dev・置き場所・2 つのファイルで 1 つのプラグイン・インストーラ・macOS / Windows の手作業の手順 |
| [アップデート](docs/user-guide/update.md) | 「アップデータを確認」・取り込み時の確認・ふつうは再起動が要らないこと |
| [既知の制限](docs/user-guide/known-limitations.md) | 対応しない IFC・描画の制約・手作業で修正するところ |

---

## 開発者向け

- [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) — **開発ガイド**の目次。ソースの構成、ビルド
  （`VW_SDK_DIR`）、テストとカバレッジ、lint、CI とリリース、SDK ドキュメントの在り処、
  自動アップデートの仕組み（本文は `docs/development/`）。
- [`docs/DEV-NOTES.md`](docs/DEV-NOTES.md) — **開発メモ**の目次。設計の考え方、ホームズ君
  IFC の癖、打ち切った調査（本プラグインの方針）、実装の経緯（本文は `docs/dev-notes/`）。
- [SDK リファレンス（別リポジトリ）](https://github.com/min-nano/vectorworks-developer-sdk-reference)
  — **Vectorworks SDK の実測知見**（実機でしか判明しなかった落とし穴・SDK に無い／
  機能しない API）。公式リファレンスのフォークに
  [`Findings/`](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/README.md)
  と調査用 CI を追加したもの。
- [`tests/README.md`](tests/README.md) — テストの一覧・方針・何をテストしていないか（領域ごとの
  ページは `docs/development/testing/`）。
- [`CLAUDE.md`](CLAUDE.md) — このリポジトリで作業するときの規約。

処理は **IFC 解析フェーズ（`src/parse/`）** と **VW 描画フェーズ（`src/draw/`）** に完全
分離し、両者は命令セット（`src/core/Document.h`）だけで接続します。`parse/` と `core/` は
**SDK を一切 include しない**ので、SDK 無しでコンパイル・単体テストできます。

```
IFC ファイル
   │  Phase 1: parse （SDK 非依存）
   ▼
Document（命令セット。プレーンな構造体の集まり）
   │  Phase 2: draw （Vectorworks SDK のみに依存）
   ▼
Vectorworks ネイティブオブジェクト
```

---

## ライセンス

[Apache License 2.0](LICENSE) です。著作権の表示は [NOTICE](NOTICE) に記載しています。
次のものは本ライセンスの対象外です（一覧は [NOTICE](NOTICE)）。

- `tests/fixtures/` の IFC（`minimal_grid.ifc` を除く）— ホームズ君構造EX のサンプルデータを
  書き出したもの。テストの入力として置いており、権利は元のデータの権利者にあります
- Vectorworks SDK — 本リポジトリには含まれません（Vectorworks, Inc. の条件で配布されている
  SDK を別途取得してビルドします）
