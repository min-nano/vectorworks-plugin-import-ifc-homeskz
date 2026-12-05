# ローカルでのビルド

CMake 3.20+ と、対象プラットフォームの **Vectorworks 2026 SDK** が必要です。SDK は
`VW_SDK_DIR` を **`SDKLib` を含むフォルダ**に向けて渡します（`-DVW_SDK_DIR=...` また
は環境変数）。

ローカルの既定（`VW_BUILD_CHANNEL=both`）では **stable と dev の両方**をビルドします。
dev は同じソースを `VW_DEV_BUILD` 付きでコンパイルしたもので（検算と、開発版の更新の流れを含む）、名前は
stable と同じ `min-nano_structure` です。同じ名前なので、`both` では dev をビルドツリーの `dev/` に
出します（下の成果物の場所の `build/` を `build/dev/` に読み替える）。片方だけでよければ
`-DVW_BUILD_CHANNEL=stable` / `dev` を渡します（CI は公開する種類だけをビルドします。
[チャンネルごとの挙動](auto-update/channels.md)）。

## macOS

Xcode（Vectorworks 2026 は公式に **Xcode 16.2** を対象）と **mac SDK** が必要です。

1. SDK をダウンロードして展開します:
   <https://release.vectorworks.net/latest/Vectorworks/2026-NNA-eng-mac-SDK.zip>
   （約 800 MB）。展開すると `SDKLib/` を含むフォルダができます。

2. コンフィグとビルド:

   ```sh
   cmake -S . -B build -DVW_SDK_DIR=/path/to/2026-NNA-eng-mac-SDK
   cmake --build build --config Release
   ```

   成果物は `build/min-nano_structure.vwlibrary`（殻のバンドル）と、その隣の
   `build/min-nano_structure.vwpayload`（本体）です。殻は本体を隣から読むので、
   2 つを揃えて置きます。

既定では Apple Silicon（`arm64`）向けにビルドします。ユニバーサルバイナリにするには:

```sh
cmake -S . -B build -DVW_SDK_DIR=/path/to/sdk \
  -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
```

## Windows

Visual Studio 2022（v143 ツールセット、x64）と **win SDK** が必要です。

1. SDK をダウンロードして展開します:
   <https://release.vectorworks.net/latest/Vectorworks/2026-NNA-eng-win-SDK.zip>
   展開すると `SDKLib/` を含むフォルダができます。

2. コンフィグとビルド（既定の Visual Studio ジェネレータを使います）:

   ```pwsh
   cmake -S . -B build -A x64 -DVW_SDK_DIR=C:/path/to/2026-NNA-eng-win-SDK
   cmake --build build --config Release
   ```

   成果物は `build/Release/min-nano_structure.vlb`（殻の DLL）と、その隣の
   `build/Release/min-nano_structure.vwpayload`（本体）・
   `build/Release/min-nano_structure.vwr`（リソース）です。ビルドスタンプの
   `min-nano_structure.commit` / `min-nano_structure.branch` / `min-nano_structure.shell-id`
   （どのコミット・どのブランチのビルドか・殻の ID）と更新スクリプト `vw-update.ps1` /
   `vw-token.ps1` も同じ場所に出力されます。

macOS の `.vwlibrary` バンドルと違い、Windows のプラグインは `<name>.vlb` 殻と
同名の `<name>.vwpayload` / `<name>.vwr` を**同じフォルダに一緒に**置く必要があります
（`.commit` / `.branch` / `.shell-id` と `vw-update.ps1` / `vw-token.ps1` も同梱すると
自動アップデートが機能します）。

> **アーキテクチャは x64 のみ（ARM も x64 でカバー）**
> Vectorworks の Windows 版は x64 アプリで、SDK も **x64 ライブラリのみ**を同梱して
> います（`LibWin` に ARM64 版はありません）。プラグイン DLL はホストプロセスと同じ
> アーキテクチャでないとロードされないため、ビルド対象は **x64 一択**です（`-A x64`）。
> これは **Windows on ARM でもそのまま動きます** — その環境では x64 版 Vectorworks が
> OS の x64 エミュレーション上で動作し、この x64 プラグインをそのまま読み込みます
> （ネイティブ ARM64 プラグインはエミュレート中の x64 ホストにロードできず、そもそも
> リンクもできません）。したがって ARM 向けの別ビルドは不要です。macOS 側で
> `arm64`／ユニバーサルにできるのは、Vectorworks Mac がネイティブ Apple Silicon
> アプリだからです。

## Vectorworks 2025 向けのビルド

同じソースを **Vectorworks 2025 の SDK** でもビルドできます。`-DVW_TARGET_VERSION=2025`
を渡し、`VW_SDK_DIR` を同じプラットフォームの 2025 の SDK に向けます（SDK の版と
`VW_TARGET_VERSION` は必ず揃えます）。

- SDK: <https://release.vectorworks.net/latest/Vectorworks/2025-NNA-eng-mac-SDK.zip> /
  <https://release.vectorworks.net/latest/Vectorworks/2025-NNA-eng-win-SDK.zip>
- macOS の最小 OS の既定は 2025 では `13.0`、2026 では `14.0` です
  （`CMAKE_OSX_DEPLOYMENT_TARGET` を渡せば上書きできます）。
- ソースには `VW_TARGET_VERSION`（`2026` / `2025`）が定義されます。版で SDK の API が
  違う箇所は `#if VW_TARGET_VERSION >= 2026` で分けます（SDK の差分の調査は
  SDK リファレンス側で行います。CLAUDE.md「開発の基本方針」7）。

```sh
cmake -S . -B build-2025 -DVW_TARGET_VERSION=2025 -DVW_SDK_DIR=/path/to/2025-NNA-eng-mac-SDK
cmake --build build-2025 --config Release
```

成果物の名前・形は 2026 と同じです。インストール先だけが版ごとに違います。

CI では `build.yml` の `build-mac` / `build-windows` が版ごとの行列で 2025 もビルドし、
成果物を artifact（`vwlibrary-zips-vw2025` / `vlb-zips-vw2025`）に上げます。中の配布 zip は
`<name>.vwlibrary-vw2025.zip` / `<name>.vlb-vw2025.zip` で（中身の形とファイル名は 2026 と
同じ）、`release` が 2026 用と**同じリリース**にこの名前で並べます
（[CI](ci/README.md) の「ビルドとリリース」）。名前の形と、アップデータが自分の版のものを
選ぶ仕組みは[「Vectorworks の版ごとのアセット」](auto-update/versions.md)。

手で入れるときはインストーラに版を渡します。2025 用の最新のリリース（`--tag` で開発版も）を取得し、
2025 の Plug-Ins へ入れます:

```sh
./vw-install.sh --vw 2025
```

```pwsh
powershell -ExecutionPolicy Bypass -File vw-install.ps1 -Vw 2025
```

手元の zip から入れるときも `--vw 2025`（`-Vw 2025`）を付ければ、インストール先が 2025 の
Plug-Ins になります（`--zip <file>` / `-Zip <file>` と一緒に）。入れたあとは「アップデータを
確認」で 2025 用のまま更新できます。
