"""regress.py の比較・整形・図面の選び方の単体テスト（Vectorworks なしで走る）。"""

import tempfile
import unittest
from pathlib import Path

import regress


def result(status="ok", drawn=10, commands=None, objects=None, summary_status="ok"):
    return {
        "status": status,
        "drawn": drawn,
        "commands": commands or {"柱": 3},
        "objects": objects or {"symbol": 5},
        "summary_status": summary_status,
    }


class AnomalyTests(unittest.TestCase):
    def test_success_has_no_anomaly(self):
        self.assertEqual(regress.anomalies("a.ifc", result()), [])

    def test_failure_and_nothing_drawn_are_anomalies(self):
        self.assertEqual(len(regress.anomalies("a.ifc", result(status="exit 21"))), 1)
        self.assertEqual(len(regress.anomalies("a.ifc", result(drawn=0))), 1)
        self.assertEqual(len(regress.anomalies("a.ifc", result(summary_status="exit 22"))), 1)


class DifferenceTests(unittest.TestCase):
    def test_same_results_have_no_difference(self):
        self.assertEqual(regress.differences({"a": result()}, {"a": result()}), [])

    def test_counts_status_and_membership_differ(self):
        before = {"a": result(), "gone": result()}
        after = {
            "a": result(status="exit 21", drawn=8, commands={"柱": 2}, objects={"wall": 1}),
            "new": result(),
        }
        lines = regress.differences(before, after)
        text = "\n".join(lines)
        self.assertIn("a: 成否 ok → exit 21", text)
        self.assertIn("a: 描画できた数 10 → 8", text)
        self.assertIn("a: 命令「柱」 3 → 2（-1）", text)
        self.assertIn("a: 図形「symbol」 5 → 0（-5）", text)
        self.assertIn("a: 図形「wall」 0 → 1（+1）", text)
        self.assertIn("gone: 今回は取り込んでいない", text)
        self.assertIn("new: 基準に無い", text)


class ReportTests(unittest.TestCase):
    def test_anomaly_counts_as_regression_even_when_baseline_matches(self):
        # 基準がその異常ごと記録されていても、差とは別に退行として数える。
        bad = {"a": result(drawn=0)}
        text, regressed = regress.report(bad, bad)
        self.assertTrue(regressed)
        self.assertIn("何も描画しなかった", text)

    def test_no_baseline_is_not_a_regression_by_itself(self):
        text, regressed = regress.report(None, {"a": result()})
        self.assertFalse(regressed)
        self.assertIn("基準が無い", text)


class BaselineTests(unittest.TestCase):
    def test_round_trip_and_version_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / regress.BASELINE_NAME
            path.write_text(regress.dump_baseline({"a": result()}), encoding="utf-8")
            self.assertEqual(regress.load_baseline(path), {"a": result()})
            path.write_text('{"version": 0, "results": {}}', encoding="utf-8")
            self.assertIsNone(regress.load_baseline(path))
            path.write_text("not json", encoding="utf-8")
            self.assertIsNone(regress.load_baseline(path))
            self.assertIsNone(regress.load_baseline(Path(tmp) / "missing.json"))


class PickDocumentTests(unittest.TestCase):
    """閉じる（変更を捨てる）図面を選ぶ安全弁。利用者の図面を選ばないこと。"""

    def doc(self, path, untitled=True, active=True):
        return {"path": path, "untitled": untitled, "active": active}

    def test_picks_the_new_untitled_front_document(self):
        docs = [self.doc("/u/plan.vwx", untitled=False, active=False), self.doc("/A/名称未設定 2")]
        self.assertEqual(regress.pick_new_document(docs, {"/u/plan.vwx"}), "/A/名称未設定 2")

    def test_never_picks_a_saved_or_preexisting_or_background_document(self):
        self.assertIsNone(regress.pick_new_document([self.doc("/u/a.vwx", untitled=False)], set()))
        self.assertIsNone(
            regress.pick_new_document([self.doc("/A/名称未設定 1")], {"/A/名称未設定 1"})
        )
        self.assertIsNone(
            regress.pick_new_document([self.doc("/A/名称未設定 3", active=False)], set())
        )
        self.assertIsNone(regress.pick_new_document([self.doc("")], set()))

    def test_ambiguous_paths_are_not_picked(self):
        docs = [self.doc("/A/x v2026.vwx"), self.doc("/A/x v2026.vwx", active=False)]
        self.assertIsNone(regress.pick_new_document(docs, set()))


if __name__ == "__main__":
    unittest.main()
