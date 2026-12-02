# MCP ブリッジ（`core/Bridge` ＋ `draw/McpBridge` ＋ `scripts/mcp/vw-mcp-server.py`）

利用者から見た使い方は[「MCP ブリッジ」](../user-guide/mcp-bridge.md)、経緯は
[M24](../dev-notes/milestones/m24-mcp-bridge.md) / [M30](../dev-notes/milestones/m30-mcp-resident.md) / [M38](../dev-notes/milestones/m38-local-mcp-verification.md) / [M41](../dev-notes/milestones/m41-bridge-os-timer.md) / [M42](../dev-notes/milestones/m42-bridge-lease.md)。ここは変えるときの決めごとです。

**開発版だけの道具です（M38）。** メニュー「MCP ブリッジを表示…」とパレットは dev ビルド
（PR のプレリリース。`VW_DEV_BUILD` 付き）にだけ登録し、stable（`main` のリリース）はクラスを持つ
だけで登録しません。名前はどちらも `min-nano_structure` です
（`src/ModuleMain.cpp`）。リポジトリ直下の `.mcp.json` が `scripts/mcp/vw-mcp-server.py` を
登録するので、**このリポジトリでローカルの Claude Code を起動すれば道具が使えます**
（用意の細部は利用者向けの[「用意する」](../user-guide/mcp-bridge.md#用意する)）。

## 道具

道具ごとに何をするかは利用者向けの[「使う」の表](../user-guide/mcp-bridge.md#使う)、名前・
説明・引数の真実は `draw/McpBridge.cpp` の `kTools`（下の「決めごと」）にあります。ここでは
誰が答えるか（種類）で分けます。

| 種類 | 道具 | 誰が答えるか |
| --- | --- | --- |
| Python | `vw_bridge_status` / `vw_launch` / `vw_call` / `vw_lock_status` / `vw_lock_release` | Python サーバ自身（橋が無くても一覧に並ぶ） |
| 読む | `vw_ping` / `vw_layers` / `vw_classes` / `vw_layer_objects` / `vw_object_counts` / `vw_log` / `vw_test_report` | 本体がその場で。`vw_log`（**診断ログ**）と `vw_test_report`（**実機テストの報告**。[「実機テスト」](live-test/README.md)）はファイルから読むので、本体を入れ替えたあとも読める |
| 長く走る | `vw_run_test` / `vw_test_cleanup` | 本体。1 周（片付け）が終わるまで戻らない（`vw_run_test` は、Vectorworks が居なければ Python 側が起動してから要求する。M40。`vw_test_cleanup` は Python 側が占有を解くときに呼ぶ。M42） |
| 殻に頼む | `vw_update` / `vw_restart` | 殻（本体は要求を引き取るだけ）。再起動は Python 側が橋の再接続まで見届ける |

## 決めごと

- **受け渡しの作法**（要求／応答の形・スプールのファイル名・原子的な書き方・id の綴り検査）は
  **`core/Bridge.h` ただ 1 つ**で、Python サーバはその対になる綴りを持ちます。どちらかを
  変えたら両方を直してください（`tests/vw-mcp-server.test.py` が失敗します）。
- **道具の表**（名前・説明・引数の形・種類・待ち時間）は **`draw/McpBridge.cpp` の `kTools`
  ただ 1 つ**で、Python サーバは起動時に `vw_tools` でそれを取りに行きます。**道具を追加するときに
  変更するのはその 1 行と実装 1 つだけ**で、Python 側は直しません。待ち時間（`timeoutSeconds`）も
  表が持ち、Python はそれを読んでから Claude へ見せる前に取り除きます。JSON は `core/Json`
  （ブリッジ専用）。例外は 2 つで、どちらも橋の向こうが居ない状態は Python 側でしか
  検知できないので、そこに持ちます: **再起動の見届け**（`vw_restart` と `vw_update` の
  `restarting`）と、**実機テストの起こし方**（`vw_run_test` は、橋が居なければ Vectorworks を
  起こしてから頼む。`call_with_launch`。M40）。起こすのは `vw_run_test` のときだけで、読む
  道具では起こしません（橋が落ちた理由を調べる前に覆い隠す）。
- **受け付けは殻の時計（OS のタイマー）が 1 回ずつ呼びます**（M41。`draw::serveMcpBridge` は
  待たずに戻る）。パレットが表示されている間はその JS タイマーも同じ受け付けを呼びます
  （入れ子では入らない）。殻の時計は**既定のモードにだけ登録し、undo の記録が開いている間の
  呼び出しは見送ります**（その間の書き込みは開いている記録へ混ざる。[Findings「Timers and Notifications」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Timers%20and%20Notifications.md)）。
  M30〜M40 はパレットの JS タイマーでしたが、パレットを隠す・Vectorworks が背面に回ると
  60 秒に 1 回まで間引かれ、図面が無い間は動きませんでした（[M41](../dev-notes/milestones/m41-bridge-os-timer.md)）。
  **本体の中にループを書かない**——書けば図面が再び操作できなくなります。本体のコードが
  スタックに載っている間（`PayloadInUse`）は見送ります。例外は `vw_run_test` で、その 1 周が
  終わるまで戻りません（走る前に生存の印へ `busy_until` を書き、Python はそれが未来のうちは
  印が古くても「生きている」と判定します）。
- **殻に頼む道具**（`vw_update` / `vw_restart`）は本体の中ではできません——本体は自分を
  アンロードできない（`src/PayloadSession.h`）。本体は要求を引き取って見え方の `action` に載せて返し、
  **応えません**。殻（`Extensions/ExtMcpPalette.cpp`）が本体から戻ったあとで済ませ、結末を
  次の呼び出しの `shellReport` で本体へ渡し、**そのとき載っている本体**（入れ替えたなら新しい
  ほう）が応答を書きます（`src/PayloadAbi.h` の `VwPayloadMcpServeFn`。ABI 7）。応答には
  書いた本体の `payload_commit` が付くので、入れ替えが反映されたかを Claude が確かめられます。
- **インストールの経路は 1 本のまま**です。`vw_update` が通るのは `src/UpdaterFlow.cpp` の
  `RemoteDevUpdateWith`（ダイアログを 1 枚も出さず結末を値で返す）で、手で押した確認と同じ
  `Install` を使います。
- **再起動は応答を書いてから頼みます**（先に頼むと応える者がいなくなる）。保存の確認を
  省略する手段は持ちません（作業中の図面を失う）。殻まで変わって ABI が上がった直後は新しい本体を
  古い殻が読めず橋が停止していることがあり、そのときの `vw_restart` は Python が macOS の作法で
  普通に終了させてから起動し直します（強制終了はしない）。
- **隠れていても受け付けます。** 相手は同じ計算機の同じ利用者の Claude だけで（スプールは
  0700）、取り込み・更新・再起動は**頼まれたときにしか起きません**——勝手に回る時計は持ち
  ません。M24 の往復が事故を起こしたのは、隠れたパレットが自分の判断で取り込みを回したから
  でした。**勝手に動く道具を追加するなら、この判断をやり直してください。**
- **新しく図面に書き込む道具を追加するなら**、undo の作法
  （[SDK リファレンス「Undo」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Undo.md)）を
  必ず通してください。`vw_run_test` が書くのは本番の取り込みと同じ経路（`draw/ImportRun`）だけです。
- **複数のセッションの排他は Python サーバの占有で行います**（M42。`Lease`）。サーバは
  Claude のセッションごとに 1 つ起動し、Vectorworks は 1 つしか起動できないので、**ブリッジへ
  届く操作（プラグイン側の道具すべてと `vw_launch`）は占有しているセッションだけが送れます。**
  他は要求をスプールへ書かずに断られ、`vw_lock_status` の `wait` で解放まで経過を購読します。
  占有の状態は `<スプールの第 1 候補>.lease.json` で、読み書きは OS のファイルロックの中でだけ
  行います。セッションを見分けられるのは Python 側だけなので、**プラグイン側には排他を
  持たせません**（持たせると殻・本体・ABI が変わる）。占有なしで通すのは状況を調べる道具
  （`vw_bridge_status`・`vw_lock_status`）と一覧の取得（`vw_tools`）だけです。**道具を
  追加しても占有は自動でかかる**ので、Python 側は直しません。**占有を解くときは
  `vw_test_cleanup` で実機テストを片付けます**（Python 側が呼ぶ。持ち主が片付けられずに
  解かれたら、次に占有したセッションが自分の操作の前に 1 度だけ片付ける）。
- **Vectorworks を起動するのは Python サーバ**（`vw_launch` と、`vw_run_test` の起動してから
  要求する経路。M40）で、プラグイン側には書きません（起動する前にはプラグインが居ない）。

**実機で確かめたこと**（M38・PR #188）: パレットの時計の中から
`CloseAllFilesAndQuitVectorworks` を頼んだ再起動と、`vw_run_test` の 1 周を時計の中で走らせる
ことは、どちらも実機で機能した（[M38](../dev-notes/milestones/m38-local-mcp-verification.md)）。新しく分かったことは SDK の挙動
なら `Findings/`、本プラグインの話なら [M38](../dev-notes/milestones/m38-local-mcp-verification.md) へ追加してください。
