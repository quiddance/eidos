import json
import tempfile
import unittest
from pathlib import Path

from summarize import summarize


class Results(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "raw.jsonl"
        self.rows = [
            {"kind": i, "embedded": embedded}
            for embedded in (False, True)
            for i in range(8)
        ] + [{"kind": 2, "native": True, "embedded": False}]
        for row in self.rows:
            row["ns"] = [i * 100_000 for i in range(1, 121)]
            row["gap"] = [17_000_000] * 120

    def result(self):
        self.path.write_text("".join(json.dumps(row) + "\n" for row in self.rows))
        return summarize(self.path)

    def test_nearest_rank_and_independent_cadence(self):
        resize = self.result()["embedded"]["Resize"]
        self.assertEqual(resize["work_ms"]["p95"], 11.4)
        self.assertEqual(resize["interval_ms"]["p95"], 17)
        self.assertEqual(resize["over_120_hz"], 37)
        self.assertEqual(resize["over_60_hz"], 0)

    def test_reject_partial_and_duplicate_runs(self):
        self.rows.append(self.rows[0])
        with self.assertRaises(ValueError):
            self.result()
        self.rows = self.rows[:-2]
        with self.assertRaises(ValueError):
            self.result()

    def test_reject_missing_samples(self):
        self.rows[1]["gap"].pop()
        with self.assertRaises(ValueError):
            self.result()
