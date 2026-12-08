#!/usr/bin/env python3
"""過去の物件の IFC を CLI（vw2026）で取り込み直し、前回の結果（基準）と引き比べる。

物件の IFC はリポジトリの外のフォルダに置いたまま、利用者の Vectorworks で回す
（docs/development/testing/regression.md）。フォルダの直下の IFC を名前の順に 1 件ずつ、
テンプレートから開いた新しい図面へ `min-nano-ifc-import.import_ifc` で取り込み、
解析の内訳（`ifc_summary`）・描画できた数・図面の図形の種別ごとの数を集める。

基準はフォルダの直下の `min-nano_structure-regression.json` に置く（フォルダごと別の計算機へ
持っていっても付いてくる）。退行の見方は 2 つで、どちらも 1 件でもあれば終了コード 1 を返す:

* **基準との差** … 前回と件数・成否が違う。
* **基準に依らない異常** … 取り込みが成功しなかった・何も描画しなかった。基準がその異常ごと
  記録されていると「基準どおり」になってしまうので、差とは別に数える。

標準ライブラリだけで書く（利用者の計算機に追加のパッケージを入れさせない）。比較と
整形は純粋な関数にしてあり、`test_regress.py` が Vectorworks なしで確かめる。
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path

# 基準のファイル名は M47 の改名（min-nano_structure → min-nano-ifc-import）でも据え置く。
# 物件のフォルダに既にある基準を読めなくしないため。
BASELINE_NAME = "min-nano_structure-regression.json"
PROVIDER = "min-nano-ifc-import"
# 基準の形の版。形を変えたら上げ、古い基準は「基準なし」として扱う（読み違えて差を出さない）。
BASELINE_VERSION = 1


# ---------------------------------------------------------------------------
# 比較（純粋な関数。test_regress.py が確かめる）
# ---------------------------------------------------------------------------


def anomalies(name: str, result: dict) -> list[str]:
    """基準に依らない異常を並べる。"""
    found = []
    if result.get("status") != "ok":
        found.append(f"{name}: 取り込みが成功しなかった（{result.get('status')}）")
    elif not result.get("drawn"):
        found.append(f"{name}: 何も描画しなかった（drawn=0）")
    if result.get("summary_status") != "ok":
        found.append(f"{name}: 解析の内訳を取れなかった（{result.get('summary_status')}）")
    return found


def _diff_counts(name: str, what: str, before: dict, after: dict) -> list[str]:
    lines = []
    for key in sorted(set(before) | set(after)):
        b = before.get(key, 0)
        a = after.get(key, 0)
        if a != b:
            lines.append(f"{name}: {what}「{key}」 {b} → {a}（{a - b:+d}）")
    return lines


def differences(baseline: dict, current: dict) -> list[str]:
    """基準と今回の結果の差を並べる。基準に無い・今回に無い物件もそれぞれ 1 行にする。"""
    lines = []
    for name in sorted(set(baseline) | set(current)):
        if name not in baseline:
            lines.append(f"{name}: 基準に無い（新しい物件）")
            continue
        if name not in current:
            lines.append(f"{name}: 今回は取り込んでいない（フォルダから消えた）")
            continue
        b = baseline[name]
        c = current[name]
        if b.get("status") != c.get("status"):
            lines.append(f"{name}: 成否 {b.get('status')} → {c.get('status')}")
        if b.get("drawn") != c.get("drawn"):
            lines.append(f"{name}: 描画できた数 {b.get('drawn')} → {c.get('drawn')}")
        lines += _diff_counts(name, "命令", b.get("commands", {}), c.get("commands", {}))
        lines += _diff_counts(name, "図形", b.get("objects", {}), c.get("objects", {}))
    return lines


def report(baseline: dict | None, current: dict) -> tuple[str, bool]:
    """報告の本文（Markdown）と、退行があったかを返す。"""
    found = [line for name in sorted(current) for line in anomalies(name, current[name])]
    out = ["# 回帰テストの結果", "", f"物件 {len(current)} 件", ""]
    out += ["## 基準に依らない異常", ""]
    out += [f"- {line}" for line in found] or ["なし"]
    out += ["", "## 基準との差", ""]
    if baseline is None:
        diffs: list[str] = []
        out.append("基準が無い（`--update-baseline` で今回の結果を基準にする）")
    else:
        diffs = differences(baseline, current)
        out += [f"- {line}" for line in diffs] or ["なし"]
    return "\n".join(out) + "\n", bool(found or diffs)


def load_baseline(path: Path) -> dict | None:
    """基準を読む。無い・読めない・版が違うときは None（基準なし）。"""
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    if not isinstance(data, dict) or data.get("version") != BASELINE_VERSION:
        return None
    results = data.get("results")
    return results if isinstance(results, dict) else None


def dump_baseline(results: dict) -> str:
    return (
        json.dumps(
            {"version": BASELINE_VERSION, "results": results},
            ensure_ascii=False,
            indent=2,
            sort_keys=True,
        )
        + "\n"
    )


# ---------------------------------------------------------------------------
# CLI の呼び出し
# ---------------------------------------------------------------------------


@dataclass
class Reply:
    code: int
    out: dict | None
    err: str

    @property
    def status(self) -> str:
        if self.code == 0:
            return "ok"
        reason = (self.out or {}).get("reason") if isinstance(self.out, dict) else None
        return f"exit {self.code}" + (f" ({reason})" if reason else "") + _first_line(self.err)


def _first_line(text: str) -> str:
    line = text.strip().splitlines()[0] if text.strip() else ""
    return f": {line}" if line else ""


class Cli:
    """vw2026 を呼ぶ薄い包み。再試行はしない（CLI の規約。呼び出し元が決める）。"""

    def __init__(self, exe: str, timeout: int):
        self.exe = exe
        self.timeout = timeout
        self.session: str | None = None

    def run(self, *args: str, timeout: int | None = None) -> Reply:
        cmd = [self.exe, *args]
        env = dict(os.environ)
        if self.session:
            env["VW2026_SESSION"] = self.session
        if timeout is not None:
            env["VW2026_CALL_TIMEOUT"] = str(timeout)
        proc = subprocess.run(
            cmd, capture_output=True, text=True, encoding="utf-8", env=env, check=False
        )
        try:
            out = json.loads(proc.stdout) if proc.stdout.strip() else None
        except ValueError:
            out = None
        return Reply(proc.returncode, out, proc.stderr)

    def call(self, tool: str, args: dict | None = None, timeout: int | None = None) -> Reply:
        payload = json.dumps(args or {}, ensure_ascii=False)
        return self.run("call", tool, payload, timeout=timeout)


def open_template(template: Path, opener: str | None) -> None:
    """テンプレートを OS に開かせる（Vectorworks は .sta を開くと名称未設定の新しい図面を作る）。

    CLI に図面を開くツールが無いので OS の関連付けで開く（cli の issue #134 が入ったら置き換える）。
    """
    if opener:
        subprocess.run([opener, str(template)], check=True)
    elif sys.platform == "darwin":
        subprocess.run(["open", str(template)], check=True)
    elif sys.platform == "win32":
        os.startfile(str(template))  # type: ignore[attr-defined]
    else:
        raise SystemExit("この OS ではテンプレートを開けない（--opener で開く命令を渡す）")


def pick_new_document(documents: list[dict], before: set[str]) -> str | None:
    """テンプレートから開いた図面を 1 枚だけ選ぶ。定まらなければ None。

    **このスクリプトが閉じる（変更を捨てる）のはここで選んだ図面だけ**（CLAUDE.md 方針 8）。
    取り違えて利用者の図面を閉じないよう、次を全て満たす 1 枚に限る: 名称未設定（ファイルに
    関連付いていない）・前面・テンプレートを開く前の一覧に無かった path。2 枚以上当たれば
    選ばない（名称未設定の path は重複しうる。cli の docs/plugin/tools.md「documents」）。
    """
    found = [
        d["path"]
        for d in documents
        if d.get("untitled") and d.get("active") and d.get("path") and d["path"] not in before
    ]
    paths = [d.get("path") for d in documents]
    if len(found) != 1 or paths.count(found[0]) != 1:
        return None
    return found[0]


def wait_new_document(cli: Cli, before: set[str], wait: int) -> str | None:
    """テンプレートから開いた図面が前面になるのを待ち、その path を返す。"""
    deadline = time.monotonic() + wait
    while time.monotonic() < deadline:
        reply = cli.call("documents")
        picked = pick_new_document((reply.out or {}).get("documents", []), before)
        if picked:
            return picked
        time.sleep(2)
    return None


def document_paths(cli: Cli) -> set[str]:
    reply = cli.call("documents")
    return {d.get("path") for d in (reply.out or {}).get("documents", [])}


def run_one(cli: Cli, ifc: Path, args: argparse.Namespace) -> dict:
    result: dict = {}

    summary = cli.call(f"{PROVIDER}.ifc_summary", {"ifc": str(ifc)})
    result["summary_status"] = summary.status
    commands: dict = {}
    if summary.code == 0:
        try:
            parsed = json.loads(((summary.out or {}).get("out") or {}).get("summary", "{}"))
            for element in parsed.get("elements", []):
                commands[element["label"]] = element["commands"]
        except (ValueError, KeyError, TypeError):
            result["summary_status"] = "unreadable"
    result["commands"] = commands

    before = document_paths(cli)
    open_template(args.template, args.opener)
    doc = wait_new_document(cli, before, args.open_wait)
    if doc is None:
        result.update(status="template_not_opened", drawn=0, objects={})
        return result

    imported = cli.call(f"{PROVIDER}.import_ifc", {"ifc": str(ifc)}, timeout=args.timeout)
    out = (imported.out or {}).get("out") or {}
    result["status"] = imported.status
    result["drawn"] = out.get("drawn", 0)
    log = out.get("log")

    counts = cli.call("object_counts")
    result["objects"] = {
        t["type_name"] or str(t["type"]): t["count"] for t in (counts.out or {}).get("types", [])
    }

    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        if log and Path(log).is_file():
            shutil.copyfile(log, args.out / f"{ifc.stem}.log")
        target = args.out / f"{ifc.stem}.vwx"
        if not target.exists():
            cli.call("save", {"document": doc, "to": str(target)})
            doc = str(target)
    closed = cli.call("close", {"document": doc})
    if closed.code != 0:
        print(f"  ※ 図面を閉じられなかった: {closed.status}", file=sys.stderr)
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("folder", type=Path, help="物件の IFC を置いたフォルダ（直下の *.ifc）")
    parser.add_argument("--template", type=Path, required=True, help="取り込み先の .sta")
    parser.add_argument("--cli", default="vw2026", help="CLI の実行ファイル（既定 vw2026）")
    parser.add_argument("--out", type=Path, help="図面（.vwx）と診断ログを残すフォルダ")
    parser.add_argument("--timeout", type=int, default=900, help="1 件の取り込みの待ち（秒）")
    parser.add_argument("--open-wait", type=int, default=120, help="テンプレートが開く待ち（秒）")
    parser.add_argument("--opener", help="テンプレートを開く命令（既定は OS の関連付け）")
    parser.add_argument("--update-baseline", action="store_true", help="今回の結果を基準として書く")
    args = parser.parse_args(argv)

    exe = shutil.which(args.cli)
    if exe is None:
        print(f"CLI が見つからない: {args.cli}", file=sys.stderr)
        return 2
    ifcs = sorted(p for p in args.folder.iterdir() if p.suffix.lower() == ".ifc")
    if not ifcs:
        print(f"IFC が無い: {args.folder}", file=sys.stderr)
        return 2
    if args.out:
        args.out = args.out.resolve()

    cli = Cli(exe, args.timeout)
    started = cli.run("session", "start")
    if started.code != 0 or not started.out:
        print(f"セッションを開始できない: {started.status}", file=sys.stderr)
        return 2
    cli.session = started.out["session"]

    current: dict = {}
    try:
        for i, ifc in enumerate(ifcs, 1):
            print(f"[{i}/{len(ifcs)}] {ifc.name}", file=sys.stderr)
            current[ifc.name] = run_one(cli, ifc.resolve(), args)
    finally:
        cli.run("session", "end")

    baseline_path = args.folder / BASELINE_NAME
    text, regressed = report(load_baseline(baseline_path), current)
    print(text)
    if args.out:
        # 全件がテンプレートを開けずに終わると run_one はフォルダを作らないので、ここでも作る。
        args.out.mkdir(parents=True, exist_ok=True)
        (args.out / "results.json").write_text(dump_baseline(current), encoding="utf-8")
        (args.out / "report.md").write_text(text, encoding="utf-8")
    if args.update_baseline:
        baseline_path.write_text(dump_baseline(current), encoding="utf-8")
        print(f"基準を書いた: {baseline_path}", file=sys.stderr)
        return 0
    return 1 if regressed else 0


if __name__ == "__main__":
    sys.exit(main())
