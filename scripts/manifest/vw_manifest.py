#!/usr/bin/env python3
"""cli（vw2026 / vw2025）のマニフェスト（vw2026.json / vw2025.json）を書き出す。

リリースの 1 つの版（Vectorworks 2026 か 2025）について、mac と Windows の配布 zip を読み、
cli の `vw2026 install` が読むマニフェストを標準出力へ書き出す。記法は cli の
docs/registry.md「マニフェスト」、置き方は docs/development/auto-update/cli-install.md。

- 資産の URL は GitHub のリリースの絶対参照（`releases/download/<タグ>/<名前>`）にする
  （同じマニフェストを別の場所に複製しても指す先が変わらないように。cli の規則）。
- `sha256` は zip の SHA-256（cli が取得した zip と照合する）。
- cli が拒否する zip（直下のモジュールが 1 つでない・`\\` 区切り・絶対パス・`..`・シンボリック
  リンク）は、公開する前にここで止める（公開してから利用者の `install` で失敗させないため）。
- `hooks` は書かない（フォルダの外に何も置かないため）。`live`（動作中の差し替え）もまだ
  書かない（殻に焼き込むビルドの情報を本体の側へ移すまで、cli の「提供側への要件」を
  満たさないため）。

使い方:
  vw_manifest.py --repo <owner/name> --tag <タグ> --mac-zip <zip> --windows-zip <zip>
"""

from __future__ import annotations

import argparse
import hashlib
import json
import stat
import sys
import zipfile
from pathlib import Path

# ターゲットと、そのターゲットのモジュール（zip の直下に丁度 1 つ）の拡張子と形。
# mac のビルドは arm64 のみ（CMakeLists.txt の CMAKE_OSX_ARCHITECTURES）。
TARGETS = {
    "macos-arm64": (".vwlibrary", "dir"),
    "windows-x64": (".vlb", "file"),
}


class ZipError(Exception):
    """cli が受け付けない zip。"""


def check_zip(path: Path, suffix: str, kind: str) -> str:
    """zip を cli の規則で検査し、直下のモジュールの名前を返す。"""
    modules = set()
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            name = info.filename
            if "\\" in name:
                raise ZipError(f"{path.name}: '\\' を区切りに使った項目がある: {name}")
            name = name.removeprefix("./")
            if name.startswith("/") or ".." in name.split("/"):
                raise ZipError(f"{path.name}: 展開先の外を指す項目がある: {name}")
            mode = info.external_attr >> 16
            if stat.S_ISLNK(mode):
                raise ZipError(f"{path.name}: シンボリックリンクがある: {name}")
            top, sep, _ = name.partition("/")
            if not top.lower().endswith(suffix):
                continue
            # フォルダの項目は末尾が / か、その下に項目を持つ。
            is_dir = bool(sep) or info.is_dir()
            if (kind == "dir") != is_dir:
                raise ZipError(f"{path.name}: モジュール {top} の形が違う（{kind} であるべき）")
            modules.add(top)
    if len(modules) != 1:
        raise ZipError(f"{path.name}: 直下の {suffix} が {len(modules)} 個ある（1 個であるべき）")
    return modules.pop()


def sha256_of(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def build_manifest(repo: str, tag: str, zips: dict[str, Path]) -> dict:
    """ターゲット → zip から、マニフェストの辞書を組み立てる。"""
    targets = {}
    for target, path in zips.items():
        suffix, kind = TARGETS[target]
        check_zip(path, suffix, kind)
        targets[target] = {
            "asset": f"https://github.com/{repo}/releases/download/{tag}/{path.name}",
            "sha256": sha256_of(path),
        }
    return {"manifest_version": 1, "tag": tag, "targets": targets}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo", required=True)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--mac-zip", required=True, type=Path)
    parser.add_argument("--windows-zip", required=True, type=Path)
    args = parser.parse_args(argv)
    zips = {"macos-arm64": args.mac_zip, "windows-x64": args.windows_zip}
    try:
        manifest = build_manifest(args.repo, args.tag, zips)
    except (ZipError, zipfile.BadZipFile, OSError) as e:
        print(f"vw_manifest: {e}", file=sys.stderr)
        return 1
    json.dump(manifest, sys.stdout, indent=2, ensure_ascii=False)
    sys.stdout.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
