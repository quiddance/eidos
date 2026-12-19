import json
from pathlib import Path
import re
import tempfile
import unittest
from unittest.mock import patch

import build
import gallery_receiver as receiver
from gallery_devices import Device


class ReceiverTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.source = Path(folder.name)
        self.header = self.source / 'eidos_ui.h'
        self.api = (build.ROOT / 'include/eidos_ui.h').read_text()
        self.header.write_text(self.api)
        self.config = self.source / 'eidos-build.json'
        self.config.write_text(json.dumps(dict(identifier='dev.test.gallery', cargo_manifest='Cargo.toml',
            cargo_package='sample', cargo_library='sample', native={'sources':['custom']},
            apple={'signing_identity':'Existing'})))
        self.device = Device('id', 'Phone')

    def test_apple_preserves_metadata_and_limits_secret_to_receiver_build(self):
        original = self.config.read_text()
        names = re.findall(r'\beidos_(\w+)\(', self.api)

        def deploy(source, device):
            self.assertEqual(device, self.device)
            self.assertEqual(self.config.read_text(), original)
            self.assertEqual(re.findall(r'__asm__\("_gallery_(\w+)"\)', self.header.read_text()), names)
            with patch.object(build, 'run') as run, \
                 patch.dict(build.os.environ, CARGO_TARGET_DIR=str(source / 'target')):
                archive = source / 'target/aarch64-apple-ios/release/libeidos_gallery_link.a'
                archive.parent.mkdir(parents=True, exist_ok=True)
                archive.write_bytes(b'this session')
                artifact = build.rust(source, 'aarch64-apple-ios')
                archive.write_bytes(b'other session')
                self.assertEqual(artifact.read_bytes(), b'this session')
                self.assertEqual(artifact.name, 'libeidos_gallery_link.a')
                self.assertIn('eidos-gallery-link', run.call_args.args)
                self.assertIn('device', run.call_args.args)
                env = run.call_args.kwargs['env']
                self.assertEqual(env['EIDOS_GALLERY_IDENTIFIER'], 'dev.test.gallery')
                self.assertEqual(env['EIDOS_GALLERY_PORT'], '3491')
                self.assertEqual(env['EIDOS_GALLERY_SECRET'], 'a' * 64)

        for target, runner in [('ios', receiver.gallery_apple), ('ipados-simulator', receiver.gallery_simulator)]:
            with patch.object(runner, 'deploy', side_effect=deploy) as call:
                receiver.install(self.source, target, self.device, 3491, 'a' * 64)
                call.assert_called_once()
            self.assertEqual(self.header.read_text(), self.api)
            self.assertIsNone(build.gallery_receiver.get())

    def test_android_restores_manifest_and_normal_build_after_error(self):
        manifest = self.source / 'AndroidManifest.xml'
        original = '<manifest><application/></manifest>'
        manifest.write_text(original)

        def deploy(source, device):
            self.assertIn('android.permission.INTERNET', manifest.read_text())
            self.assertIn('__asm__("gallery_ui_pointer")', self.header.read_text())
            raise ValueError('disconnected')

        with patch.object(receiver.gallery_android, 'deploy', side_effect=deploy):
            with self.assertRaisesRegex(ValueError, 'disconnected'):
                receiver.install(self.source, 'android', self.device, 4291, 'b' * 64)
        self.assertEqual(manifest.read_text(), original)
        self.assertEqual(self.header.read_text(), self.api)
        with patch.object(build, 'run') as run:
            self.assertEqual(build.rust(self.source, 'aarch64-linux-android').name, 'libsample.a')
            self.assertNotIn('--features', run.call_args.args)
            self.assertIsNone(run.call_args.kwargs['env'])


if __name__ == '__main__':
    unittest.main()
