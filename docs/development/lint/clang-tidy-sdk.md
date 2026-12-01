# SDK 依存コードの静的解析（`tidy-mac` / `tidy-windows`）

**SDK 依存コードの静的解析（`build.yml` の `tidy-mac` / `tidy-windows`）** — 同じ
`.clang-tidy` ルールを、SDK がないとコンパイルできない側（`src/draw/*.cpp`・
`src/Extensions/*.cpp`・`src/payload/*.cpp` と `ModuleMain.cpp` / `Updater.cpp` /
`PayloadHost.cpp` / `PayloadSession.cpp`。一覧は `scripts/clang-tidy-sdk.sh`）にも
適用します。`src/draw/` `src/Extensions/` `src/payload/` はグロブで集めるため、要素や PIO を
追加しても対象漏れが起きません（`core/` `parse/` を `lint.yml` がグロブで集めるのと同じ理屈）。

- **`tidy-mac`** — `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` で生成した compile
  database に対して clang-tidy を実行し、`#if GS_MAC` 側の分岐を解析します。
- **`tidy-windows`** — Visual Studio ジェネレータは compile database を出力しない
  ため、解析専用に **Ninja + clang-cl** でビルドせずに再コンフィグして database を
  生成し、Windows 側の分岐（`Updater.cpp` の `#if GS_WIN` にある `Widen` / `Narrow` /
  `OwnModulePath` / `RunBundledScript`、`PayloadHost.cpp` の `#if defined(_WIN32)` 側）を
  解析します。

macOS が `GS_MAC`、Windows が `GS_WIN` の分岐をそれぞれ担当するので、両者を合わせて
**すべての行**が clang-tidy でチェックされます。

**なぜ独立したジョブなのか（速度）** — clang-tidy はビルドを走らせずに解析するので
PCH が使えず（`VW_ENABLE_PCH`）、1 翻訳単位ごとに SDK のアンブレラヘッダを丸ごと
読み直すため 1 本あたり 30〜40 秒かかります。当初はこれをビルドジョブの中で 15 本
直列に回していて、**Windows ジョブの 12 分 41 秒のうち 10 分 10 秒**（mac は 7 分 44 秒の
うち 6 分 40 秒）がこの 1 ステップでした。そこで 4 段階で速くしています。

1. **翻訳単位をランナーのコア数ぶん並列に解析する**（Windows 4 コア・mac 3 コア）。
   対象一覧と並列実行は **`scripts/clang-tidy-sdk.sh`** が持ち、両ジョブが同じ
   スクリプトを呼ぶので一覧は 1 か所にしかありません。
2. **ビルドと並走させる**。解析をビルドジョブから独立したジョブへ出したことで、
   ビルドの後ろに積まれなくなりました。
3. **翻訳単位を複数のランナーへ分ける**（`strategy.matrix.shard`）。1 台の中の並列は
   コア数で頭打ちになり、実測で 4 コアのランナーは 4 並列でも 2.5 倍程度しか出ません
   （並列効率 63%）。そこから先を縮めるにはランナーを増やすしかないので、
   `clang-tidy-sdk.sh -s I/N` で対象そのものを分割します。割り当てはラウンドロビンで、
   **全シャードの和がちょうど元の一覧**になります（重複も漏れもありません）。
   分割数を変えるのは `matrix.shard` のリストを 1 か所いじるだけです
   （`strategy.job-total` がそのままスクリプトへ渡ります）。`fail-fast: false` なので、
   片方のシャードで検出が出てももう片方は最後まで走ります — 1 つ直すたびに次が
   出てくる、という進み方を避けるためです。
4. **前と同じ入力の翻訳単位は解析ごと飛ばす**（`clang-tidy-sdk.sh -c`）。
   [「clang-tidy の結果キャッシュ」](clang-tidy-cache.md)。

**ゲートは緩めていません。** `release` ジョブの `needs` には 2 つのビルドジョブに加えて
`tidy-mac` / `tidy-windows` も入っているので、**ビルドが成功していても clang-tidy が
通らなければリリースは公開されません**。解析はビルドと同時に走っているため、この
ゲートを保っても所要時間は増えません。

解析用の compile database は、**その実行がビルドするチャンネル 1 つ**に絞って生成します
（`-DVW_BUILD_CHANNEL`。PR は `dev`、`main` は `stable`）。既定の `both` のままだと
1 ソースにつき database のエントリが 2 つでき、clang-tidy が同じファイルを 2 回解析して
所要時間が倍になっていました（Windows で約 9 分）。チャンネル間の差は `VW_DEV_BUILD`
の定義だけ（`#ifdef VW_DEV_BUILD` で囲んだ dev だけのコード——MCP ブリッジ・実機テスト・
検算など。`src/draw/Verify.h` の `VW_DRAW_VERIFY` もこれから決まります）で、PR が dev 側、
`main` が stable 側を解析するので、パイプライン全体では両方が解析されます。

バージョンについて: SDK 非依存の `lint.yml` と `tidy-mac` は clang 18 に固定して
います。`tidy-windows` は、ランナーの MSVC 標準ライブラリヘッダが要求する版（`LLVM_MIN_MAJOR`。
現在は 22）以上の LLVM を使います。ヘッダが古い Clang を `static_assert`（`error STL1000`）で拒み、
その版の組み込み関数を使うため、clang-cl / clang-tidy がそれを解析できる新しさである必要がある
からです。使う LLVM は「Select an LLVM new enough for the runner's MSVC headers」の段が次の順に
選び、`LLVM_BIN` として後の段へ渡します。

1. ランナーイメージに入っている LLVM（`C:\Program Files\LLVM`）
2. Visual Studio に同梱の LLVM（`VC\Tools\Llvm\x64\bin`。vswhere で探す）
3. どちらも古ければ、`LLVM_CHOCO_VERSION` に固定した版を `choco` で入れる

3 を常に行わないのは、以前 `choco install llvm` で毎回入れ直していたとき、実測で**既に入っている
ものの入れ直しに毎回 11〜31 秒**かかっていたためです。ランナーイメージ 20261111 で MSVC が 14.52
（Clang 22 以上を要求）になった一方、イメージの LLVM は 20 のままだったため、3 を加えました。
ランナーイメージが要求をさらに上げたら、`LLVM_MIN_MAJOR` と `LLVM_CHOCO_VERSION` を合わせて
上げます（下限より古い LLVM しか無ければ、パースエラーの山ではなくその旨のメッセージで失敗します）。
clang-tidy の版は結果キャッシュの鍵に入っているので、使う LLVM が変わると最初の 1 回は全てを
解析し直します。

`tidy-windows` の clang-tidy は他のジョブ（clang 18）より新しいので、clang-tidy 19 以降に加わった
検査のうち本リポジトリで指摘の出るものは `.clang-tidy` で無効にしています（一覧と理由は
`.clang-tidy` の注釈）。有効にしたままだと Windows のジョブだけがその規則を課し、同じソースが
Linux・macOS では通って Windows でだけ落ちるためです。固定している clang を上げるときに、全ての
ジョブでまとめて有効にします。clang 18 にもある検査が新しい版で検出を広げた場合（
`bugprone-exception-escape` など）は、無効にせず、指摘に従って直します。Ninja も同様にイメージに入っているものを使います。

`tidy-windows` に vcvars（`msvc-dev-cmd`）のステップもありません。clang-cl は MSVC
ツールチェインと Windows SDK をレジストリ／vswhere から自力で見つけるので、`INCLUDE` /
`LIB` を環境へ流し込む必要がなく、その 12〜17 秒も不要でした（compile database は
どちらでもバイト単位で同一になります）。代わりに clang-cl は**絶対パス**で指定して
います — ランナーの PATH には Visual Studio 同梱の LLVM（`VC\Tools\Llvm\x64\bin`）も
入っており、`clang-cl` という名前がどちらに解決されるかを運任せにしないためです。

> **このジョブの所要時間を測るときの注意:** clang-tidy ステップの実時間は、同じ作業
> でも**ランナーによって 1.4 倍ほど振れます**（同一の 1 翻訳単位が、あるホストでは
> 25 秒、別のホストでは 37 秒）。したがって**2 つの run を比べてもチューニングの
> 良し悪しは分かりません**。実際 `tidy-windows` の構成は、その誤りによって一度「修正」され、
> 元に戻された経緯があります。比較するときは A と B を**同一ジョブ内で交互に**測り、
> 最後にもう一度 A を測ってドリフトの対照とすること。
