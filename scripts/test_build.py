import importlib.util
from pathlib import Path
import tempfile
import json
import plistlib
import datetime
import sys
import subprocess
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

    def test_native_sources_and_registration(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory)
            (source / 'native').mkdir()
            (source / 'native/plugin.c').write_text('void register_plugin(void) {}')
            (source / 'eidos-build.json').write_text(json.dumps({'native': {'sources': ['native'], 'init': 'register_plugin'}}))
            self.assertEqual(build.native_sources(source, 'linux'), [(source / 'native/plugin.c').resolve()])
            wrapper = build.registration(source, 'linux').read_text()
            self.assertIn('register_plugin(registry)', wrapper)
            (source / 'native/unsupported.swift').write_text('')
            with self.assertRaisesRegex(ValueError, 'unsupported'): build.native_sources(source, 'linux')

    def test_entitlements_validation_and_signing_preserves_values(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory)
            requested = {'com.apple.security.app-sandbox': True}
            (source / 'entitlements.plist').write_bytes(plistlib.dumps(requested))
            settings = {'entitlements': 'entitlements.plist'}
            (source / 'eidos-build.json').write_text(json.dumps({'apple': settings}))
            self.assertEqual(build.apple_settings(source), settings)
            with patch.object(build, 'run') as run, patch.object(build.subprocess, 'check_output', return_value=plistlib.dumps(requested)):
                build.sign_apple(source, source / 'App.app', settings, False, False)
                self.assertIn('--entitlements', run.call_args_list[0].args)
                self.assertEqual(run.call_args_list[1].args[:3], ('codesign', '--verify', '--strict'))
            with self.assertRaisesRegex(ValueError, 'issued provisioning profile'):
                build.sign_apple(source, source / 'App.app', settings, True, False)
            (source / 'entitlements.plist').write_bytes(plistlib.dumps(['invalid']))
            with self.assertRaisesRegex(ValueError, 'dictionary'): build.apple_settings(source)

    def test_profile_identity_expiry_and_entitlement_grants(self):
        profile = {'ExpirationDate': datetime.datetime.now() + datetime.timedelta(days=1),
                   'Platform': ['iOS'], 'ApplicationIdentifierPrefix': ['TEAM'], 'TeamIdentifier': ['TEAM'],
                   'Entitlements': {'application-identifier': 'TEAM.dev.example.*',
                                    'com.apple.developer.team-identifier': 'TEAM', 'feature': True}}
        self.assertEqual(build.validate_profile(profile, 'dev.example.app', {'feature': True}, True), ['TEAM'])
        for identifier, requested in [('other.app', {}), ('dev.example.app', {'com.apple.developer.web-browser-engine.host': True})]:
            with self.assertRaises(ValueError): build.validate_profile(profile, identifier, requested, True)
        self.assertEqual(build.validate_profile(profile, 'dev.example.app', {'com.apple.security.cs.allow-jit': True, 'feature': True}, True), ['TEAM'])
        profile['ExpirationDate'] = datetime.datetime.now() - datetime.timedelta(days=1)
        with self.assertRaisesRegex(ValueError, 'expired'): build.validate_profile(profile, 'dev.example.app', {}, True)

    @unittest.skipUnless(sys.platform == 'darwin', 'requires local Apple signing tools')
    def test_real_ad_hoc_bundle_preserves_requested_entitlements(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory)
            bundle = source / 'Test.app'; bundle.mkdir()
            (source / 'main.c').write_text('int main(void) { return 0; }')
            subprocess.run(['xcrun', 'clang', str(source / 'main.c'), '-o', str(bundle / 'Test')], check=True)
            (bundle / 'Info.plist').write_bytes(plistlib.dumps({'CFBundleIdentifier': 'dev.eidos.signingtest',
                'CFBundleExecutable': 'Test', 'CFBundlePackageType': 'APPL'}))
            requested = {'com.apple.security.app-sandbox': True}
            (source / 'entitlements.plist').write_bytes(plistlib.dumps(requested))
            build.sign_apple(source, bundle, {'entitlements': 'entitlements.plist'}, False, False)
            actual = plistlib.loads(subprocess.check_output(['codesign', '--display', '--entitlements', ':-', str(bundle)]))
            self.assertEqual(actual, requested)

    def test_numeric_sdk_version_order(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name in ['9.0.0', '30.0.16248370', '28.0.13004108']:
                (root / name).mkdir()
            self.assertEqual(build.latest(root).name, '30.0.16248370')

if __name__ == '__main__': unittest.main()
