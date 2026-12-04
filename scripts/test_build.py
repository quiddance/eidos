import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('eidos_build', Path(__file__).with_name('build.py'))
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)

class BuildTests(unittest.TestCase):
    def test_numeric_sdk_version_order(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name in ['9.0.0', '30.0.16248370', '28.0.13004108']:
                (root / name).mkdir()
            self.assertEqual(build.latest(root).name, '30.0.16248370')

if __name__ == '__main__': unittest.main()
