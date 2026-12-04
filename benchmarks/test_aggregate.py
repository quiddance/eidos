import unittest
from aggregate import aggregate, statistics, markdown_report


class AggregateTests(unittest.TestCase):
    def test_nearest_rank_and_invalid_samples(self):
        self.assertEqual(statistics(list(range(1, 101)))["p95_ns"], 95)
        for bad in ([], [float("nan")], [-1], [True]):
            with self.assertRaises(ValueError):
                statistics(bad)

    def test_only_matching_cpu_workloads_are_compared(self):
        def report(name, raw):
            return {"unit": "ns", "implementation": name, "warmup": 20, "environment": {"device": "same", "build_mode": "release"},
                    "list": [{"records": 1000, "operation": "jump", "viewport": [360, 480], "raw": raw}],
                    "drawing": [{"groups": 100, "bitmap": [800, 600], "raw": raw, "update_raw": raw}]}
        result = aggregate([("macos", "native.json", report("AppKit native", [2, 4, 6])),
                            ("macos", "eidos.json", report("Eidos AppKit", [4, 8, 12]))])
        self.assertEqual(len(result["comparisons"]), 3)
        self.assertEqual(result["comparisons"][0]["eidos_over_native"]["p50_ns"], 2)
        self.assertFalse(result["presentation_measured"])
        self.assertIsNone(result["refresh_rate_verified"])
        self.assertEqual(result["results"][0]["raw_ns"], [2, 4, 6])
        mismatched = report("Eidos AppKit", [4])
        mismatched["list"][0]["viewport"] = [240, 480]
        mismatched["drawing"] = []
        result = aggregate([("macos", "native.json", report("native", [2])),
                            ("macos", "eidos.json", mismatched)])
        self.assertEqual(result["comparisons"], [])

    def test_wrappers_metadata_and_environment_matching(self):
        def run(name, device):
            return {"unit": "ns", "implementation": name, "environment": {"device": device},
                    "drawing": [{"groups": 100, "bitmap": [800, 600], "raw": [10],
                                 "update_raw": [2], "measurement_kind": "bitmap", "display_list_ops": 705,
                                 "bitmap_mean_channel_error": 0.25}]}
        wrapper = {"baseline": run("native", "a"), "eidos": run("eidos", "b")}
        report = aggregate([("macos", "wrapper.json", wrapper)])
        self.assertEqual(report["comparisons"], [])
        self.assertEqual(report["results"][0]["display_list_ops"], 705)
        self.assertEqual(report["results"][1]["measurement_kind"], "retained_list_update_cpu")
        self.assertIn("unverified", markdown_report(report))
        wrapper["eidos"]["environment"] = {"device": "a"}
        self.assertEqual(len(aggregate([("macos", "x", wrapper)])["comparisons"]), 2)


if __name__ == "__main__":
    unittest.main()
