import hashlib
import json
from pathlib import Path
import tempfile
import subprocess
import sys
import unittest
from unittest.mock import patch

from run_guest import install, run, verify_runtime


def fixture(path, content):
    path.mkdir()
    (path / "chrome").write_bytes(content)
    (path / "eidos-runtime.json").write_text(json.dumps({
        "files": {"chrome": hashlib.sha256(content).hexdigest()}, "bytes": len(content)}))


class RuntimeTests(unittest.TestCase):
    def test_supervisor_records_actual_nonzero_exit(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            child = subprocess.Popen([sys.executable, "-c", "raise SystemExit(7)"],
                                     start_new_session=True)
            with patch("run_guest.install", return_value=root / "runtime"), \
                 patch("run_guest.retired"), patch("run_guest.socket.socket"), \
                 patch("run_guest.subprocess.Popen", return_value=child), \
                 self.assertRaises(RuntimeError):
                run(root, root, 9227, 5)
            receipt = json.loads((root / "exit.json").read_text())
            self.assertEqual(receipt["exit_code"], 7)
            self.assertFalse(receipt["timed_out"])

    def test_unknown_runtime_content_is_preserved(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "runtime"
            fixture(path, b"old")
            (path / "user-file").write_text("keep")
            with self.assertRaises(ValueError): verify_runtime(path)
            self.assertEqual((path / "user-file").read_text(), "keep")

    def test_upgrade_preserves_current_as_single_rollback(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fixture(root / "source", b"new")
            fixture(root / "runtime", b"current")
            fixture(root / "runtime.rollback", b"old")
            with patch("run_guest.retired") as retirement:
                result = install(root / "source", root)
            self.assertEqual(retirement.call_count, 2)
            self.assertEqual((result / "chrome").read_bytes(), b"new")
            self.assertEqual((root / "runtime.rollback/chrome").read_bytes(), b"current")
            self.assertFalse((root / "runtime.next").exists())

    def test_unknown_successor_prevents_mutation(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fixture(root / "source", b"new")
            fixture(root / "runtime", b"current")
            (root / "runtime.next").mkdir()
            with patch("run_guest.retired"), self.assertRaises(ValueError):
                install(root / "source", root)
            self.assertEqual((root / "runtime/chrome").read_bytes(), b"current")


if __name__ == "__main__":
    unittest.main()
