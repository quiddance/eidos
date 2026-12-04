import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from stage_runtime import stage
from run_guest import verify_runtime


class StageTests(unittest.TestCase):
    def test_failed_input_verification_or_build_cannot_stage(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for invalid in ({"protected_inputs_unchanged": False},
                            {"complete": False}, {"steps": [{"returncode": 1}]},
                            {"steps": []}):
                terminal = {"complete": True, "protected_inputs_unchanged": True,
                            "steps": [{"returncode": 0}], **invalid}
                (root / "terminal.json").write_text(json.dumps(terminal))
                with self.assertRaises(ValueError):
                    stage(root, root, root / "ui.so", root / "runtime")
                self.assertFalse((root / "runtime").exists())

    def test_pages_are_in_verified_inventory(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, engine, output = (root / name for name in ("source", "engine", "runtime"))
            source.mkdir()
            engine.mkdir()
            for name in ("chrome_crashpad_handler", "resources.pak", "chrome_100_percent.pak",
                         "chrome_200_percent.pak", "icudtl.dat", "snapshot_blob.bin"):
                (source / name).write_text(name)
            (engine / "terminal.json").write_text(json.dumps({
                "complete": True, "protected_inputs_unchanged": True,
                "steps": [{"returncode": 0}], "plan_sha256": "fixture"}))
            for name in ("chrome", "libui_ozone.so", "libEidosChromiumUI.so"):
                (engine / name).write_text(name)
            stage(source, engine, engine / "libEidosChromiumUI.so", output)
            manifest = verify_runtime(output)
            for name in ("first.html", "second.html"):
                path = output / "pages" / name
                self.assertEqual(hashlib.sha256(path.read_bytes()).hexdigest(),
                                 manifest["files"]["pages/" + name])


if __name__ == "__main__":
    unittest.main()
