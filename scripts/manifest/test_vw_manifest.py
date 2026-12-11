"""vw_manifest.py の単体テスト（python -m unittest discover -s scripts/manifest）。"""

import hashlib
import io
import json
import stat
import tempfile
import unittest
import zipfile
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

import vw_manifest

REPO = "min-nano/vectorworks-plugin-import-ifc-homeskz"


def make_zip(path: Path, entries: dict[str, bytes | None], links: tuple[str, ...] = ()) -> Path:
    """entries の名前 → 内容（None はフォルダ）で zip を作る。links はシンボリックリンクにする。"""
    with zipfile.ZipFile(path, "w") as z:
        for name, data in entries.items():
            info = zipfile.ZipInfo(name)
            if data is None:
                info.external_attr = (stat.S_IFDIR | 0o755) << 16
                z.writestr(info, b"")
            else:
                mode = stat.S_IFLNK if name in links else stat.S_IFREG
                info.external_attr = (mode | 0o644) << 16
                z.writestr(info, data)
    return path


MAC = {
    "min-nano-ifc-import.vwlibrary/": None,
    "min-nano-ifc-import.vwlibrary/Contents/MacOS/min-nano-ifc-import": b"shell",
    "min-nano-ifc-import.vwpayload": b"payload",
    "cli-tools.json": b"{}",
}
WIN = {
    "min-nano-ifc-import.vlb": b"shell",
    "min-nano-ifc-import.vwpayload": b"payload",
    "cli-tools.json": b"{}",
}


class ManifestTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_writes_absolute_assets_and_sha256(self):
        mac = make_zip(self.dir / "min-nano-ifc-import.vwlibrary.zip", MAC)
        win = make_zip(self.dir / "min-nano-ifc-import.vlb.zip", WIN)
        out = io.StringIO()
        with redirect_stdout(out):
            code = vw_manifest.main(
                [
                    "--repo",
                    REPO,
                    "--tag",
                    "0.0.0-abc1234",
                    "--mac-zip",
                    str(mac),
                    "--windows-zip",
                    str(win),
                ]
            )
        self.assertEqual(code, 0)
        manifest = json.loads(out.getvalue())
        self.assertEqual(manifest["manifest_version"], 1)
        self.assertEqual(manifest["tag"], "0.0.0-abc1234")
        self.assertEqual(set(manifest["targets"]), {"macos-arm64", "windows-x64"})
        mac_target = manifest["targets"]["macos-arm64"]
        self.assertEqual(
            mac_target["asset"],
            f"https://github.com/{REPO}/releases/download/0.0.0-abc1234/"
            "min-nano-ifc-import.vwlibrary.zip",
        )
        self.assertEqual(mac_target["sha256"], hashlib.sha256(mac.read_bytes()).hexdigest())
        self.assertNotIn("hooks", mac_target)
        self.assertNotIn("live", mac_target)

    def test_2025_zip_names_are_kept(self):
        mac = make_zip(self.dir / "min-nano-ifc-import.vwlibrary-vw2025.zip", MAC)
        win = make_zip(self.dir / "min-nano-ifc-import.vlb-vw2025.zip", WIN)
        manifest = vw_manifest.build_manifest(REPO, "t", {"macos-arm64": mac, "windows-x64": win})
        self.assertTrue(
            manifest["targets"]["windows-x64"]["asset"].endswith(
                "/t/min-nano-ifc-import.vlb-vw2025.zip"
            )
        )

    def assert_rejected(self, entries, suffix=".vlb", kind="file", links=()):
        path = make_zip(self.dir / "x.zip", entries, links)
        with self.assertRaises(vw_manifest.ZipError):
            vw_manifest.check_zip(path, suffix, kind)

    def test_rejects_backslash_separators(self):
        self.assert_rejected({"min-nano-ifc-import.vlb": b"x", "sub\\file.txt": b"y"})

    def test_rejects_paths_outside_the_folder(self):
        self.assert_rejected({"min-nano-ifc-import.vlb": b"x", "../evil": b"y"})
        self.assert_rejected({"min-nano-ifc-import.vlb": b"x", "/evil": b"y"})

    def test_rejects_symlinks(self):
        self.assert_rejected({"min-nano-ifc-import.vlb": b"x", "link": b"target"}, links=("link",))

    def test_requires_exactly_one_module_of_the_right_shape(self):
        self.assert_rejected({"cli-tools.json": b"{}"})
        self.assert_rejected({"a.vlb": b"x", "b.vlb": b"y"})
        # mac のモジュールはフォルダ（バンドル）でなければならない。
        self.assert_rejected({"a.vwlibrary": b"x"}, suffix=".vwlibrary", kind="dir")
        # Windows のモジュールはファイルでなければならない。
        self.assert_rejected({"a.vlb/": None, "a.vlb/x": b"y"})

    def test_bad_zip_fails_with_a_message(self):
        bad = self.dir / "bad.zip"
        bad.write_bytes(b"not a zip")
        err = io.StringIO()
        with redirect_stderr(err), redirect_stdout(io.StringIO()):
            code = vw_manifest.main(
                ["--repo", REPO, "--tag", "t", "--mac-zip", str(bad), "--windows-zip", str(bad)]
            )
        self.assertEqual(code, 1)
        self.assertIn("vw_manifest:", err.getvalue())


if __name__ == "__main__":
    unittest.main()
