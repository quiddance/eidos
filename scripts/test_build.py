import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('eidos_build', Path(__file__).with_name('build.py'))
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)

class BuildTests(unittest.TestCase):
    def test_windows_embeds_required_native_manifest(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory)
            with patch.object(build, 'capture', return_value='host: x86_64-pc-windows-msvc'), patch.object(build, 'rust', return_value=source / 'app.lib'), patch.object(build, 'run') as run:
                build.windows(source)
            arguments = run.call_args.args
            self.assertIn('/utf-8', arguments)
            self.assertIn('/MANIFEST:EMBED', arguments)
            self.assertIn('/MANIFESTINPUT:' + str(source / 'eidos.manifest'), arguments)

    def test_unicode_application_metadata(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'eidos-build.json').write_bytes('{"title":"日本語 🦀"}'.encode('utf-8'))
            self.assertEqual(build.metadata(root)['title'], '日本語 🦀')

    def test_numeric_sdk_version_order(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name in ['9.0.0', '30.0.16248370', '28.0.13004108']:
                (root / name).mkdir()
            self.assertEqual(build.latest(root).name, '30.0.16248370')

if __name__ == '__main__': unittest.main()
