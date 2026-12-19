import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import gallery
import gallery_devices
import gallery_simulator
from gallery_devices import Device


class GalleryTests(unittest.TestCase):
    def test_package_path_can_follow_target(self):
        args = gallery.parse_args(['cli', '--target', 'android', 'examples/rust-gallery', '--doctor'])
        self.assertEqual(args.path, Path('examples/rust-gallery'))
        self.assertTrue(args.doctor)

    def test_device_selection_never_falls_back_from_an_explicit_request(self):
        a = Device('id1', 'Phone', udid='udid')
        b = Device('id2', 'Phone')
        offline = Device('id3', 'Tablet', 'Unlock this device')
        self.assertEqual(gallery_devices.select([a, offline], None, 'ios'), a)
        self.assertEqual(gallery_devices.select([a, b], 'udid', 'ios'), a)
        self.assertEqual(gallery_devices.select([a, b], 'id2', 'ios'), b)
        for requested in [None, 'Phone', 'unknown']:
            with self.assertRaisesRegex(ValueError, '--device ID'):
                gallery_devices.select([a, b], requested, 'ios')
        with self.assertRaisesRegex(ValueError, 'Unlock'):
            gallery_devices.select([a, offline], 'id3', 'ios')
        with self.assertRaisesRegex(ValueError, 'USB debugging'):
            gallery_devices.select([], None, 'android')

    def test_doctor_and_failed_checks_never_install(self):
        args = gallery.parse_args(['cli', '--target', 'android', '--doctor'])
        with patch.object(gallery, 'devices', return_value=[Device('serial', 'Pixel')]), \
             patch.object(gallery.gallery_android, 'check', return_value=[]) as check, \
             patch.object(gallery.gallery_android, 'deploy') as deploy, \
             patch('sys.stdout'), patch('sys.stderr'):
            self.assertEqual(gallery.run_mobile(Path('src'), args, []), 0)
            args.doctor = False
            self.assertEqual(gallery.run_mobile(Path('src'), args, ['Missing Rust target']), 1)
            check.return_value = ['Missing SDK']
            self.assertEqual(gallery.run_mobile(Path('src'), args, []), 1)
            deploy.assert_not_called()

    def test_unavailable_rust_target_shows_install_command(self):
        with patch.object(gallery.shutil, 'which', return_value='rustc'), \
             patch.object(gallery.build, 'capture', return_value='/missing/rustlib'):
            for platform, triple in [('ios', 'aarch64-apple-ios'), ('android', 'aarch64-linux-android'),
                                     ('ipados-simulator', 'aarch64-apple-ios-sim')]:
                self.assertIn('rustup target add ' + triple, gallery.rust_check(platform)[0])

    def test_simulator_uses_only_booted_matching_family(self):
        result = {'devices': {'com.apple.CoreSimulator.SimRuntime.iOS-26-5': [
            {'udid': 'a', 'name': 'Phone', 'deviceTypeIdentifier': 'type.iPhone-17'},
            {'udid': 'b', 'name': 'Tablet', 'deviceTypeIdentifier': 'type.iPad-Pro'},
        ]}}
        with patch.object(gallery.build, 'capture', return_value=json.dumps(result)):
            self.assertEqual(gallery.devices('ios-simulator'), [Device('a', 'Phone')])
            self.assertEqual(gallery.devices('ipados-simulator'), [Device('b', 'Tablet')])
        with patch.object(gallery.build, 'apple') as apple, patch.object(gallery.build, 'run') as run, \
             patch.object(gallery.build, 'metadata', return_value={'target':'ios','identifier':'org.test'}):
            gallery_simulator.deploy(Path('src'), Device('a', 'Phone'))
            apple.assert_called_once_with(Path('src'), 'ios-simulator')
            self.assertEqual(run.call_args_list[0].args[2:4], ('install', 'a'))
            self.assertEqual(run.call_args_list[1].args[-2:], ('a', 'org.test'))

    def test_signing_overrides_are_local_to_the_generated_project(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / 'host'
            source.mkdir()
            profile = Path(tmp) / 'custom.mobileprovision'
            profile.write_bytes(b'profile')
            (source / 'eidos-build.json').write_text('{"identifier":"original.id"}')
            args = gallery.parse_args(['cli', '--target', 'ios', '--bundle-id', 'org.test',
                '--profile', str(profile), '--signing-identity', 'Dev'])
            gallery.prepare_apple(source, args)
            config = gallery.build.metadata(source)
            self.assertEqual(config['identifier'], 'org.test')
            self.assertEqual(config['apple']['signing_identity'], 'Dev')
            self.assertEqual((source / config['apple']['provisioning_profile']).read_bytes(), b'profile')
            gallery.prepare_apple(source, gallery.parse_args(['cli', '--target', 'ios-simulator']))
            self.assertEqual(gallery.build.metadata(source)['apple'], {})

    def test_mobile_watch_flags(self):
        args = gallery.parse_args(['cli', '--target', 'ios', '--watch', '--tokens', 'x', '--doctor'])
        self.assertTrue(args.watch and args.doctor)
        self.assertEqual(args.tokens, Path('x'))
        for flags in [['--list-devices', '--watch'], ['--target', 'android', '--tokens', 'x'],
                      ['--device', 'phone'], ['--doctor'], ['--target', 'android', '--device', '']]:
            with patch('sys.stderr'), self.assertRaises(SystemExit):
                gallery.parse_args(['cli', *flags])

    def test_catalog_sources_include_local_dependencies(self):
        root = gallery.build.ROOT.resolve()
        catalog = root / "examples/rust-gallery"
        paths = gallery.watch_paths(catalog / "Cargo.toml")
        files = gallery.snapshot(paths)
        self.assertIn(root / "Cargo.toml", files)
        self.assertIn(catalog / "src/lib.rs", files)
        self.assertIn(root / "crates/eidos/src/tokens.rs", files)
        self.assertNotIn(catalog / "tokens.json", files)
        self.assertNotIn(root / "examples/rust-form/src/lib.rs", files)

    def test_only_publish_new_successful_builds(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp).resolve()
            manifest = folder / "Cargo.toml"
            library = folder / "libcatalog.so"
            marker = folder / "current"
            cargo = subprocess.CompletedProcess([], 0, stdout=json.dumps({
                "reason": "compiler-artifact",
                "manifest_path": str(manifest),
                "filenames": [str(library)],
            }).encode())
            with patch.object(gallery.subprocess, "run", return_value=cargo):
                library.write_bytes(b"first")
                self.assertTrue(gallery.compile_library(manifest, folder, "linux", 1))
                self.assertTrue(gallery.compile_library(manifest, folder, "linux", 2))
                self.assertEqual(marker.read_text(), "1")
                cargo.returncode = 1
                library.write_bytes(b"second")
                self.assertFalse(gallery.compile_library(manifest, folder, "linux", 3))
                self.assertEqual(marker.read_text(), "1")
                cargo.returncode = 0
                self.assertTrue(gallery.compile_library(manifest, folder, "linux", 4))
                self.assertEqual(marker.read_text(), "4")
                self.assertEqual((folder / "story-1.so").read_bytes(), b"first")
                self.assertEqual((folder / "story-4.so").read_bytes(), b"second")


if __name__ == "__main__":
    unittest.main()
