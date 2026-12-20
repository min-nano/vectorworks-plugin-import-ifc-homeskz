# インストール

（利用者向けのページの一覧は [`README.md`](../../README.md#使い方とドキュメント)）

## インストーラで入れる（通常の手順）

Vectorworks を終了してから、使用している Vectorworks の版に合わせて次を実行します。最新の stable を
`Plug-Ins/min-nano-ifc-import/` へ配置します。

```sh
# --- macOS（ターミナル）---------------------------------------------------------
curl -fsSLO https://github.com/min-nano/vectorworks-plugin-import-ifc-homeskz/releases/latest/download/vw-install.sh
bash vw-install.sh              # Vectorworks 2026
bash vw-install.sh --vw 2025    # Vectorworks 2025
```

```pwsh
# --- Windows（PowerShell）-------------------------------------------------------
iwr -UseBasicParsing -OutFile vw-install.ps1 `
  https://github.com/min-nano/vectorworks-plugin-import-ifc-homeskz/releases/latest/download/vw-install.ps1
powershell -ExecutionPolicy Bypass -File vw-install.ps1            # Vectorworks 2026
powershell -ExecutionPolicy Bypass -File vw-install.ps1 -Vw 2025   # Vectorworks 2025
```

続いて次の 2 つを行います。

1. **Vectorworks を起動し、プラグインを有効化します。** このプラグインは**未署名**（Apple Developer ID
   署名なし、Vectorworks 開発者クレデンシャルなし）で配布されるため、Vectorworks は起動時に
   「開発元不明のプラグイン」の確認を表示し、プラグインを「無効」とすることがあります。その場合は
   `min-nano-ifc-import` を選択して「有効化」し、Vectorworks を再起動します。未署名のプラグインでは
   想定どおりの挙動です。
2. **コマンドをワークスペースに追加します。** ツール ▸ ワークスペース ▸ 現在のワークスペースを編集 ▸
   *メニュー* を開きます。**みんなの IFC 取り込み**カテゴリに、このプラグインのコマンドがまとまって
   入っています——**IFC (ホームズ君) 取り込み…** と **アップデータを確認 (みんなの IFC 取り込み)** を、
   好きなメニューへドラッグしてください（2 つとも追加しておくと、更新を思い立ったときにすぐ確認
   できます）。macOS と Windows で同じ手順です。

以下は、配布物の構成・stable と dev・インストーラの詳しい指定・手作業での配置の説明です。

## cli で入れる

[コマンドラインプラグイン](https://github.com/min-nano/vectorworks-plugin-command-line-interface)の CLI
（`vw2026` / `vw2025`）を使っている場合は、それで入れることもできます。min-nano のレジストリを指定して、
Vectorworks を終了してから実行します。

```sh
export VW2026_REGISTRY=https://raw.githubusercontent.com/min-nano/vectorworks-plugin-command-line-interface/main/registry/vw2026.json
vw2026 install min-nano-ifc-import@latest
# {"outcome":"installed","name":"min-nano-ifc-import",…}
```

- Vectorworks 2025 では `VW2025_REGISTRY`・`vw2025.json`・`vw2025` に置き換えます。
- **cli で入れたものは cli で更新します。** 更新でも同じ URL のレジストリを渡します（上の `VW2026_REGISTRY` を
  設定してあればそのまま `vw2026 install min-nano-ifc-import@latest`）。cli はインストールしたときの URL を記録し、
  更新では一字一句同じ URL を求めるので、URL は書き換えずに上のものを使います。メニュー「アップデータを確認」は
  更新せず、`--registry` で URL を渡す形のコマンドを案内します（[アップデート](update.md)）。
- 上の「インストーラで入れる」で既に入れている場合は、cli は同じ名前のフォルダを上書きしません。先にアンインストーラ
  （下記「インストーラの詳細」の `vw-uninstall`）で取り除いてから実行します。

## 配布物とチャンネル

このプラグインは**未署名**（Apple Developer ID 署名なし、Vectorworks
開発者クレデンシャルなし）で配布されます。

**プラグインは 1 つ（`min-nano-ifc-import`。表示名「みんなの IFC 取り込み」）です。**
ビルドは [GitHub のリリース](https://github.com/min-nano/vectorworks-plugin-import-ifc-homeskz/releases)
から取得し、どれも同じ名前なので、入れたものが前のものを置き換えます。

- **stable** — `main` のビルドのリリース（タグ `0.0.0-<短い sha>`）。最新のものを
  [`latest`](https://github.com/min-nano/vectorworks-plugin-import-ifc-homeskz/releases/latest)
  で取得します。通常はこちらを使います。
- **dev** — PR を開いている作業ブランチのビルドのプレリリース（タグ
  `dev-<ブランチ名>-<PR 番号>-<短い sha>`。push のたびに増え、PR を閉じると消えます）。
  作業中のブランチを試すときに使います。

stable と dev を並べて入れることはできません（同じ名前なので置き換わります）。dev を試した後に
stable へ戻すには、stable を入れ直します。

**Vectorworks 2026 と 2025 のどちらでも使えます。** 同じリリースに版ごとの配布 zip が
並んでいます（2026 用は `min-nano-ifc-import.vwlibrary.zip` / `min-nano-ifc-import.vlb.zip`、
2025 用は `min-nano-ifc-import.vwlibrary-vw2025.zip` / `min-nano-ifc-import.vlb-vw2025.zip`）。
**使っている Vectorworks の版のものを入れてください**——別の版のものは読み込まれません。
下のインストーラは `--vw 2025`（Windows は `-Vw 2025`）で 2025 用を選びます。一度入れれば、
「アップデータを確認」は自分の版のものだけを取りに行きます
（[「アップデート」](update.md)）。以下のパスの `2026` は、2025 なら `2025` に読み替えて
ください。

## 置き場所: プラグインは自分のフォルダを 1 つ持つ

配布物は **`Plug-Ins` の直下ではなく、プラグイン名のフォルダ**に入ります。

```
~/Library/Application Support/Vectorworks/2026/Plug-Ins/
  └── min-nano-ifc-import/
        ├── min-nano-ifc-import.vwlibrary
        ├── min-nano-ifc-import.vwpayload
        └── vw-uninstall.sh
```

こうしておくと**そのプラグインのものが 1 か所に閉じる**ので、消したいときはフォルダを
1 つ捨てるだけで済みます（同梱の `vw-uninstall.sh` / `vw-uninstall.ps1` も同じことを
します）。下記のインストーラを使えば、この形は自動的に作られます。

## 2 つのファイルで 1 つのプラグイン

**配布物は 2 つに割れています。** どちらも上のフォルダへ、**必ず一緒に**置いて
ください（片方だけでは動きません）。

| ファイル | 何か |
| --- | --- |
| `min-nano-ifc-import.vwlibrary`（mac）／ `min-nano-ifc-import.vlb`（win） | **殻**。Vectorworks が起動時に読み込むモジュールで、メニューと PIO（柱記号・耐力壁）の登録・アップデートを持ちます |
| `min-nano-ifc-import.vwpayload` | **中身**。取り込みの処理と PIO の作図がすべて入っています。殻がこれを自分で読み込みます |

こう割ってあるのは、**アップデートで Vectorworks を再起動しなくて済むように**するため
です（[「アップデート」](update.md)）。`.vwpayload` は Vectorworks から見ればただのファイルなので、
プラグインとして二重に読み込まれることはありません。

## インストーラの詳細

**リリースにはインストーラのスクリプトが一緒に置いてあります。** これを落として実行すれば、
配布 zip の取得・展開・隔離解除・アドホック署名・`Plug-Ins` への配置まで全部やります。
**構成ファイルが増えても、その時点の正しい構成で入ります**（インストーラはリリースごとに
一緒に更新されるため）。

```sh
# --- macOS -------------------------------------------------------------------
curl -fsSLO https://github.com/min-nano/vectorworks-plugin-import-ifc-homeskz/releases/latest/download/vw-install.sh
bash vw-install.sh                       # 最新の stable を入れる（Vectorworks 2026）
bash vw-install.sh --vw 2025             # Vectorworks 2025 向けの最新の stable を入れる
bash vw-install.sh --tag dev-<slug>-<PR 番号>-<短い sha>  # 開発版（プレリリースのタグ）を入れる（2025 なら --vw 2025 も付ける）
```

```pwsh
# --- Windows -----------------------------------------------------------------
iwr -UseBasicParsing -OutFile vw-install.ps1 `
  https://github.com/min-nano/vectorworks-plugin-import-ifc-homeskz/releases/latest/download/vw-install.ps1
powershell -ExecutionPolicy Bypass -File vw-install.ps1            # Vectorworks 2026
powershell -ExecutionPolicy Bypass -File vw-install.ps1 -Vw 2025   # Vectorworks 2025
```

インストール先は Vectorworks 2026（`--vw 2025` なら 2025）のユーザフォルダ内の
`Plug-Ins/min-nano-ifc-import/`（stable も dev も同じ）です。別の場所に
入れたいときは `--plugins-dir <パス>`（Windows は `-PluginsDir <パス>`）で `Plug-Ins` に
あたる場所を指定してください
（プラグイン名のフォルダはその中に作られます）。入れ終わったら、上記「インストーラで入れる
（通常の手順）」の手順 1・2——Vectorworks を起動してプラグインを有効化し、コマンドを
ワークスペースに追加する——だけ行ってください。

**取り除くとき**も同じ場所にスクリプトがあります（インストールすると
`Plug-Ins/min-nano-ifc-import/vw-uninstall.sh` にも入ります）。

```sh
bash vw-uninstall.sh --name min-nano-ifc-import     # このプラグインを取り除く
bash vw-uninstall.sh --name min-nano_structureDev  # 以前の開発版（別の名前だったもの）を取り除く
```

```pwsh
powershell -ExecutionPolicy Bypass -File vw-uninstall.ps1 -Name min-nano-ifc-import     # このプラグイン
powershell -ExecutionPolicy Bypass -File vw-uninstall.ps1 -Name min-nano_structureDev  # 以前の開発版
```

`--name`（Windows は `-Name`）を省くと、`Plug-Ins` の中で見つかったものを 1 つだけ
取り除きます（以前の開発版 `min-nano_structureDev` も残っているときは、どちらを消すか名前で
指定してください）。アンインストーラの既定の場所は Vectorworks 2026 の `Plug-Ins` です。
2025 から取り除くときは `--plugins-dir`（Windows は `-PluginsDir`）で 2025 の `Plug-Ins` を
指定してください。

以下は、zip を自分で展開して置く**手作業の手順**です。

## macOS

プラグインの入れ物は `min-nano-ifc-import.vwlibrary` バンドルで、リソースはバンドル内に
含まれます。**中身（`min-nano-ifc-import.vwpayload`）はバンドルの隣**に置きます（バンドルの
署名はリソースまで封をするので、中に入れると差し替えたときに署名が壊れます）。

1. **バンドルと `.vwpayload` をローカルディスクに置きます**（iCloud Drive は不可 — iCloud が
   ダウンロード隔離フラグを付け直すことがあります）。置き場所は Vectorworks 2026 の
   ユーザフォルダ内の `Plug-Ins/min-nano-ifc-import/` です（`Plug-Ins` は
   Vectorworks ▸ 環境設定 ▸ *ユーザフォルダ* から探せます。`min-nano-ifc-import`
   フォルダは自分で作ります）。

2. Gatekeeper がブロックしないよう、**macOS の隔離フラグを解除します**:

   ```sh
   xattr -dr com.apple.quarantine min-nano-ifc-import.vwlibrary
   xattr -d  com.apple.quarantine min-nano-ifc-import.vwpayload
   ```

   CI ビルドは既に**アドホック署名済み**です（Apple Silicon がバイナリをロードするために
   必須。無料であり、Developer ID 署名ではありません）。それでも macOS が「壊れている」と
   言う場合は、自分で署名し直してください:

   ```sh
   codesign --force --deep --sign - min-nano-ifc-import.vwlibrary
   codesign --force --sign - min-nano-ifc-import.vwpayload
   ```

3. **Vectorworks を起動します。** プラグインが未署名のため、Vectorworks 2026 は起動時に
   「不明／未署名のプラグイン」警告を表示し、既定で無効化することがあります。警告を
   了解してプラグインを有効化してください — 署名とクレデンシャルの無いプラグインでは
   想定どおりの挙動です。

4. **コマンドをワークスペースに追加します**（上記「インストーラで入れる（通常の手順）」の手順 2）。

## Windows

プラグインの入れ物は `min-nano-ifc-import.vlb`（DLL）で、リソースは同名の別ファイルとして
隣に置きます（SDK の Windows での作法）。

1. **`min-nano-ifc-import.vlb` と `min-nano-ifc-import.vwpayload` と `min-nano-ifc-import.vwr` を
   一緒に**、Vectorworks 2026 のユーザフォルダ内の `Plug-Ins/min-nano-ifc-import/` へ
   置きます（`min-nano-ifc-import` フォルダは自分で作ります）。3 つは同名・同フォルダで
   ある必要があります。自動アップデートも使うなら、配布 zip の直下にあるものを
   `vw-install.ps1` 以外**すべて**一緒に置きます（`min-nano-ifc-import.commit`・
   `min-nano-ifc-import.branch`・`min-nano-ifc-import.shell-id`・`vw-update.ps1`・
   `vw-token.ps1`・`vw-uninstall.ps1` など。インストーラと同じ置き方です）。

2. **Vectorworks を起動します**（未署名の警告は macOS と同じ）。

3. **コマンドをワークスペースに追加します**（上記「インストーラで入れる（通常の手順）」の手順 2）。
