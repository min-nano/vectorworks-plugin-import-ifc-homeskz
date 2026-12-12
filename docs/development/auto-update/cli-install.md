# cli（`vw2026 install`）で入れる

（このフォルダのページの一覧は[開発ガイドの目次「自動アップデート」](../../DEVELOPMENT.md#自動アップデート)）

本プラグインは、自前のインストーラとアップデータのほかに、
[コマンドラインプラグイン](https://github.com/min-nano/vectorworks-plugin-command-line-interface)の CLI
（`vw2026` / `vw2025`）でも入れられます。CLI は **min-nano のレジストリ**（CLI のリポジトリの
`registry/vw2026.json`・`vw2025.json`。CLI の `docs/registry.md`「min-nano のレジストリ」）から名前
`min-nano-ifc-import` を引き、リリースのアセットのマニフェストを読んで配置します（cli #135）。
既定のレジストリ（CLI に埋め込むもの）には載せません。

## マニフェスト

リリース（main の stable も PR の dev プレリリースも）に、版ごとのマニフェストを載せます。

| アセット | 対象 | 指す zip |
| --- | --- | --- |
| `vw2026.json` | Vectorworks 2026（`vw2026`） | `min-nano-ifc-import.vwlibrary.zip`（`macos-arm64`）・`min-nano-ifc-import.vlb.zip`（`windows-x64`） |
| `vw2025.json` | Vectorworks 2025（`vw2025`） | `min-nano-ifc-import.vwlibrary-vw2025.zip`・`min-nano-ifc-import.vlb-vw2025.zip` |

- `build.yml` の `release` ジョブが、公開の直前に `scripts/manifest/vw_manifest.py` で書き出します。
  `tag` は公開するリリースのタグ、`asset` はそのリリースの zip の絶対 URL、`sha256` は zip の SHA-256 です。
- **zip が CLI の規則に合わなければ、公開する前に失敗します**（直下のモジュールが 1 つでない・`\` 区切り・
  展開先の外を指す項目・シンボリックリンク。CLI の `docs/registry.md`「zip の構成」）。利用者の
  `install` で初めて失敗させないためです。
- 配布 zip は自前のインストーラと同じものです（中身をそのまま `<Plug-Ins>/min-nano-ifc-import/` に置く点も
  同じ）。zip に同梱しているインストーラ・アンインストーラ（`vw-install.*`・`vw-uninstall.*`）もフォルダに
  置かれますが、CLI は使いません。
- **`hooks` は書きません。** フォルダの外に何も置かないためです。
- **`live`（Vectorworks を終了せずに本体を差し替える）はまだ書きません。** CLI は、版ごとに変わるもの（ビルドの
  情報）を `live.paths` の中に置くことを求めますが、本プラグインはブランチと sha を殻（mac は `Info.plist`、
  Windows は `.commit`・`.branch`）に持つためです。CLI で入れたものの更新は、Vectorworks を終了してから行います。
- タグの規則は自前のアップデータと同じです（main は `0.0.0-<短い sha>`、PR は `scripts/dev-tag.sh`）。
  CLI では `latest` が最新の stable（GitHub の `releases/latest`）を、それ以外はそのタグのリリースを指します。

## 自前のアップデータとの分担

**CLI で入れたものは CLI で更新します**（CLI の「提供側への要件」の「独自のインストーラ・アップデータと併用
しない」）。自前のインストーラはフォルダごと置き換えるので、CLI のインストールの記録（`vw2026-install.json`）が
消え、以後 CLI では更新もアンインストールもできなくなる（CLI は記録の無いフォルダに触れない）ためです。

- 殻のアップデータは、プラグインのフォルダの直下に**自分の版の CLI の記録**（2026 は `vw2026-install.json`、
  2025 は `vw2025-install.json`）があり、その中身が CLI の書いたもの（`record_version` を持つ）なら、何も
  インストールしません（`IUpdaterHost::CliInstaller`・`UpdaterParse::IsCliInstallRecord`）。
  - メニュー「アップデータを確認」（`Manual`）では、CLI で更新するよう案内します
    （`vw2026 install min-nano-ifc-import@latest --registry <min-nano のレジストリの URL>`。2025 は `vw2025` と
    `vw2025.json`）。本プラグインは CLI の既定のレジストリに載せない（CLI #135）ので、`--registry` を付けないと
    `in no registry (looked in: default)` で失敗する（#243）。URL はインストールの案内と一字一句同じにする
    （CLI はインストールの記録の `registry` と同一の文字列を更新で求める）。
  - 取り込みコマンドの頭の確認（`Silent`）では、何も表示せずに取り込みへ進みます。
- 以前、CLI のツールを実機で試すために手で置いた空の記録（`{}`。[CLI の提供者](../../dev-notes/design/cli-provider.md)）は
  CLI の記録ではないので、自前のアップデータはこれまでどおり動きます。
- 自前のインストーラで入れたものは、これまでどおり自前のアップデータで更新します。

## 自前のインストーラで入れたものから移る

CLI は、記録の無い同じ名前のフォルダ（自前のインストーラで入れたもの）を上書きしません。移るときは、
先に自前のアンインストーラで取り除いてから `vw2026 install` します（[インストール](../../user-guide/install.md)の
「cli で入れる」）。
