# 過去の物件で通し直す回帰テスト（CLI）

**実際にやった物件の IFC を、利用者の Vectorworks で CLI（`vw2026`）から取り込み直し、前回の
結果（基準）と引き比べる**スクリプトです（`scripts/regression/regress.py`）。

## なぜ

無 SDK のテスト（`tests/`）は解析側を実 IFC で押さえていますが、リポジトリは public なので、
**置けるのは公開してよい見本だけ**です。退行を最もよく捕まえるのは実際にやった物件で、しかも
`draw/` の実描画は CI では検証できません（`CLAUDE.md`「テスト方針」）。そこで**物件はリポジトリの
外のフォルダに置いたまま、利用者の計算機で回します**。

以前は dev ビルドだけのメニュー（PR #126）として作りかけましたが、頼っていた実機テストの仕組みを
M45 で廃止したので、**CLI のツール `min-nano-ifc-import.import_ifc`（#219）を外から呼ぶ形**に
作り直しました。本番の取り込みコマンドには 1 行も足しません（`CLAUDE.md`「本番の取り込みコマンドに
ほかの入口の都合を書かない」）。

## 使い方

前提: Vectorworks が起動していて、cli（`vw2026`）と本プラグインの CLI のツールが使えること
（`vw2026 tools` に `min-nano-ifc-import.import_ifc` が載る。`docs/dev-notes/design/cli-provider.md`）。
本プラグインはまだ `vw2026 install` で配布していないので、cli が提供者として認識するには、同ページの
手順どおりインストールの記録（`{}`）を手で置きます（cli の issue #135 で配布方法を移行するまでの暫定）。
テンプレートを開いたときにフォントの置き換えなどのダイアログが出ない設定にしておきます（cli の
[推奨設定](https://github.com/min-nano/vectorworks-plugin-command-line-interface/blob/main/docs/recommended-settings.md)。
ダイアログの最中に書き込むツールを呼ぶと Vectorworks が異常終了しうる。cli の issue #183）。

```bash
# 1 回目: 今の結果を基準にする（物件のフォルダの直下に min-nano_structure-regression.json を書く）
python3 scripts/regression/regress.py ~/物件IFC --template tests/fixtures/Default_2026.sta --update-baseline

# 2 回目以降: 基準と引き比べる（退行が 1 件でもあれば終了コード 1）
python3 scripts/regression/regress.py ~/物件IFC --template tests/fixtures/Default_2026.sta --out ~/回帰の結果
# # 回帰テストの結果
# 物件 12 件
# ## 基準に依らない異常
# なし
# ## 基準との差
# - 伏図次郎【2階】.ifc: 命令「柱」 141 → 139（-2）
```

`--out` を渡すと、物件ごとの図面（`<名前>.vwx`）と診断ログ（`<名前>.log`）、結果（`results.json`）と
報告（`report.md`）をそのフォルダに残します。図面を残さなければ、取り込んだ図面は保存せずに閉じます。

## 1 件ごとの手順

フォルダの直下の `*.ifc` を名前の順に、1 件ずつ次を行います（全体を 1 つのセッションで占有する）。

1. `ifc_summary` で解析の内訳（要素ごとの命令の数）を取る。
2. テンプレート（`.sta`）を OS に開かせ（Vectorworks は名称未設定の新しい図面を作る）、`documents` で
   その図面が前面になるのを待つ。CLI に図面を開くツールが無いため（cli の issue #134。入ったら置き換える）。
3. `import_ifc` で取り込み、描画できた数と診断ログのパスを受け取る。
4. `object_counts` で図面の図形を種別ごとに数える。
5. （`--out` があれば保存してから）`close` で図面を閉じる。

## 退行の見方

| | 見るもの |
| --- | --- |
| **基準との差** | 前回と成否・描画できた数・要素ごとの命令の数・種別ごとの図形の数が違う。物件の増減も 1 行にする |
| **基準に依らない異常** | 取り込みが成功しなかった・何も描画しなかった・解析の内訳を取れなかった |

後者を別に数えるのが要点です。**基準がその異常ごと記録されていると「基準どおり」になってしまい**、
ずっと壊れたままの物件が差だけを見ていると永久に見えなくなります。

基準は物件のフォルダの直下に置くので、フォルダごと別の計算機へ持っていっても付いてきます。形を
変えたら `BASELINE_VERSION` を上げ、古い基準は「基準なし」として扱います（読み違えて差を出さない）。

## 閉じる図面の安全弁

`close` は保存されていない変更を確認なしに捨てます（cli の `docs/plugin/tools.md`）。このスクリプトが
閉じるのは **`pick_new_document` が選んだ 1 枚だけ**です: 名称未設定・前面・テンプレートを開く前の
一覧に無かった path、の全てを満たし、しかも 1 枚に定まるもの。利用者が開いている図面は選ばず、定まら
なければその物件は `template_not_opened` として飛ばします（`CLAUDE.md` 方針 8。`test_regress.py` の
`PickDocumentTests` が押さえる）。

## テスト

比較・整形・基準の読み書き・閉じる図面の選び方は純粋な関数にしてあり、`scripts/regression/test_regress.py`
が Vectorworks なしで確かめます（CI の `lint.yml` の `ruff` ジョブ。手元では
`python3 -m unittest discover -s scripts/regression`）。CLI と Vectorworks を相手にする部分は実機で
確かめます。
