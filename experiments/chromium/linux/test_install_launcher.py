import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from install_launcher import guarded_write, install


class LauncherTests(unittest.TestCase):
    def test_direct_launch_quotes_path_and_has_no_debug_endpoint(self):
        with tempfile.TemporaryDirectory() as temporary:
            destination = Path(temporary).resolve() / "browser's files"
            runtime = destination / "runtime"
            runtime.mkdir(parents=True)
            chrome = runtime / "chrome"
            chrome.write_text('#!/bin/sh\nprintf "%s\\n" "$@" > "$EIDOS_TEST_ARGS"\n'
                              'printf "%s" "$EIDOS_EXPERIMENT_PAGES" > "$EIDOS_TEST_PAGES"\n')
            chrome.chmod(0o755)
            (runtime / "pages").mkdir()
            for name in ("first.html", "second.html"):
                (runtime / "pages" / name).write_text(name)
            (runtime / "eidos-runtime.json").write_text(json.dumps({
                "files": {str(path.relative_to(runtime)): hashlib.sha256(path.read_bytes()).hexdigest()
                          for path in (chrome, runtime / "pages/first.html", runtime / "pages/second.html")}}))
            desktop = destination / "browser.desktop"
            install(destination, desktop)
            arguments = destination / "arguments"
            pages = destination / "pages-environment"
            subprocess.run([str(destination / "launch")],
                           env=dict(os.environ, EIDOS_TEST_ARGS=str(arguments),
                                    EIDOS_TEST_PAGES=str(pages)), check=True)
            actual = arguments.read_text().splitlines()
            self.assertIn("--user-data-dir=" + str(destination / "profile"), actual)
            self.assertIn("--ozone-platform=x11", actual)
            self.assertEqual(pages.read_text(), str(runtime / "pages"))
            self.assertFalse(any("remote-debugging" in value or "no-sandbox" in value for value in actual))
            self.assertIn("Name=Eidos Browser", desktop.read_text())

    def test_unknown_file_and_symlink_are_preserved(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "launch"
            path.write_text("user content")
            with self.assertRaises(ValueError): guarded_write(path, "replacement", 0o755)
            self.assertEqual(path.read_text(), "user content")
            link = Path(temporary) / "link"
            link.symlink_to(path)
            with self.assertRaises(ValueError): guarded_write(link, "replacement", 0o755)


if __name__ == "__main__":
    unittest.main()
