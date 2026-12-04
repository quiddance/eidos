import importlib.util
from pathlib import Path
import shutil
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('linux_eidos_runner', Path(__file__).with_name('run-eidos.py'))
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class GeneratedSourcesTest(unittest.TestCase):
    def test_current_modified_and_missing_sources(self):
        repository = Path(__file__).resolve().parents[3]
        with tempfile.TemporaryDirectory() as directory:
            generated = Path(directory) / 'generated'
            shutil.copytree(repository / 'backends/linux', generated)
            shutil.copy2(repository / 'include/eidos_ui.h', generated / 'eidos_ui.h')
            runner.verify_generated(repository, generated)
            header = generated / 'eidos_ui.h'
            original = header.read_bytes()
            header.write_bytes(original + b'\n/* stale ABI */\n')
            with self.assertRaisesRegex(SystemExit, 'eidos_ui.h.*Regenerate'):
                runner.verify_generated(repository, generated)
            header.write_bytes(original)
            (generated / 'layout.h').unlink()
            with self.assertRaisesRegex(SystemExit, 'layout.h.*Regenerate'):
                runner.verify_generated(repository, generated)


if __name__ == '__main__':
    unittest.main()
