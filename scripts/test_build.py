from contextlib import ExitStack
import importlib.util
from pathlib import Path
import tempfile
import json
import plistlib
import datetime
import sys
import subprocess
import unittest
import xml.etree.ElementTree as ET
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('eidos_build', Path(__file__).with_name('build.py'))
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)

class SwiftObjectTests(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        self.root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        stack.enter_context(patch('builtins.print'))
        self.cache = self.root / 'objects'
        (self.root / 'include').mkdir()
        stack.enter_context(patch.object(build, 'ROOT', self.root))
        stack.enter_context(patch.object(build, 'capture', return_value='/sdk'))
        stack.enter_context(patch.object(build, 'rust', side_effect=lambda source, triple: source / 'app.a'))
        self.sign = stack.enter_context(patch.object(build, 'sign_apple'))
        self.run = stack.enter_context(patch.object(build, 'run', side_effect=self.compile_objects))

    def compile_objects(self, *args):
        if '-output-file-map' in args:
            output_map = Path(args[args.index('-output-file-map') + 1])
            for output in json.loads(output_map.read_text()).values():
                Path(output['object']).write_bytes(b'object')

    def project(self, name, **native):
        source = self.root / name
        source.mkdir()
        config = {'identifier': 'dev.eidos.' + name, 'title': name, 'native': native}
        (source / 'eidos-build.json').write_text(json.dumps(config))
        (source / 'main.swift').touch()
        (source / 'eidos_ui.h').touch()
        return source

    def test_identical_hosts_compile_once_and_link_each_app(self):
        apps = [self.project('first'), self.project('second')]
        for app in apps:
            build.apple(app, 'ios-simulator', check_objects=self.cache)
        compile_call, first, second = self.run.call_args_list
        self.assertIn('-c', compile_call.args)
        objects = set(self.cache.rglob('*.o'))
        self.assertEqual(len(objects), 2)  # main.swift and generated registration
        for app, link in zip(apps, [first, second]):
            self.assertTrue(objects.issubset(link.args))
            self.assertIn(app / 'app.a', link.args)
            self.assertEqual(link.args[-1], app / 'build/Eidos.app/Eidos')
        self.assertEqual(self.sign.call_count, 2)

    def test_recompile_changed_inputs_and_missing_objects(self):
        source = self.project('example')
        swift, header = source / 'main.swift', source / 'eidos_ui.h'
        def compile_host(sdk='/sdk', triple='arm64'):
            return build.check_swift_objects(self.cache, 'macosx', sdk, triple, [swift], header, source)
        initial = compile_host()
        self.assertEqual(compile_host(), initial)
        self.run.assert_called_once()
        initial[0].unlink()
        self.assertEqual(compile_host(), initial)
        self.assertEqual(self.run.call_count, 2)
        initial[0].write_bytes(b'')
        self.assertEqual(compile_host(), initial)
        self.assertEqual(self.run.call_count, 3)
        self.assertNotEqual(compile_host(sdk='/other'), initial)
        self.assertNotEqual(compile_host(triple='x86_64'), initial)
        for path in [swift, header, self.root / 'include/shared.h']:
            previous = compile_host()
            path.write_text('// changed')
            self.assertNotEqual(compile_host(), previous)

    def test_normal_external_watch_and_native_builds_bypass_reuse(self):
        for name, native in [('normal', {}), ('external', {'entry': 'external'}), ('watch', {}),
                             ('init', {'init': 'register'}), ('extra', {'sources': ['native']})]:
            with self.subTest(name=name):
                source = self.project(name, **native)
                if name == 'extra':
                    (source / 'native').mkdir()
                    (source / 'native/plugin.swift').touch()
                options = {} if name == 'normal' else {'check_objects': self.cache}
                build.apple(source, 'macos', watch=name == 'watch', **options)
                self.assertIn(source / 'ApplicationNative.swift', self.run.call_args.args)
                self.assertFalse(self.cache.exists())

class BuildTests(unittest.TestCase):
    def test_device_entitlements_use_exact_app_id_without_copying_profile_grants(self):
        profile = {'ApplicationIdentifierPrefix': ['PREFIX'], 'Entitlements': {
            'application-identifier': 'PREFIX.org.example.*',
            'com.apple.developer.team-identifier': 'TEAM',
            'get-task-allow': True,
        }}
        signed = build.device_entitlements(profile, 'org.example.gallery', {'user-grant': True})
        self.assertEqual(signed, {'application-identifier': 'PREFIX.org.example.gallery',
                                  'com.apple.developer.team-identifier': 'TEAM', 'user-grant': True})
        with self.assertRaisesRegex(ValueError, 'application-identifier'):
            build.device_entitlements(profile, 'org.example.gallery', {'application-identifier': 'PREFIX.org.example.other'})

    def test_apple_application_bundle_layout(self):
        for target, executable, plist in [
            ('macos', 'Contents/MacOS/Eidos', 'Contents/Info.plist'),
            ('ios-simulator', 'Eidos', 'Info.plist'),
            ('ipados-simulator', 'Eidos', 'Info.plist'),
        ]:
            with self.subTest(target=target), tempfile.TemporaryDirectory() as directory:
                source = Path(directory)
                (source / 'eidos-build.json').write_text(json.dumps({'identifier': 'dev.eidos.layout', 'title': 'Layout'}))
                bundle = source / 'build/Eidos.app'
                if target == 'macos':
                    bundle.mkdir(parents=True)
                    (bundle / 'Eidos').write_text('stale flat executable')
                    (bundle / 'Info.plist').write_text('stale flat metadata')
                    (bundle / 'Contents/Resources').mkdir(parents=True)
                    (bundle / 'Contents/Resources/owned.txt').write_text('retained resource')
                    (bundle / '_CodeSignature').mkdir()
                    (bundle / '_CodeSignature/CodeResources').write_text('stale signature')
                with patch.object(build, 'rust', return_value=source / 'app.a'), patch.object(build, 'capture', return_value='/sdk'), patch.object(build, 'run') as run, patch.object(build, 'sign_apple') as sign:
                    build.apple(source, target)
                swift = next(call.args for call in run.call_args_list if 'swiftc' in call.args)
                self.assertEqual(swift[-1], bundle / executable)
                info = plistlib.loads((bundle / plist).read_bytes())
                self.assertEqual(info['CFBundleExecutable'], 'Eidos')
                self.assertEqual(info['CFBundleIdentifier'], 'dev.eidos.layout')
                self.assertEqual(sign.call_args.args[1], bundle)
                if target == 'macos':
                    self.assertFalse((bundle / 'Eidos').exists())
                    self.assertFalse((bundle / 'Info.plist').exists())
                    self.assertFalse((bundle / '_CodeSignature').exists())
                    self.assertEqual((bundle / 'Contents/Resources/owned.txt').read_text(), 'retained resource')

    def test_apple_profile_location(self):
        for mobile, relative in [(False, 'Contents/embedded.provisionprofile'), (True, 'embedded.mobileprovision')]:
            with self.subTest(mobile=mobile), tempfile.TemporaryDirectory() as directory:
                source = Path(directory); bundle = source / 'Test.app'
                (bundle / 'Contents').mkdir(parents=True)
                (source / 'profile').write_bytes(b'owned profile')
                settings = {'provisioning_profile': 'profile', 'signing_identity': 'Example', '_profile_teams': ['TEAM']}
                with patch.object(build, 'run'), patch.object(build.subprocess, 'check_output', return_value='TeamIdentifier=TEAM\n'):
                    build.sign_apple(source, bundle, settings, mobile, False)
                self.assertEqual((bundle / relative).read_bytes(), b'owned profile')

    def test_windows_winui_project(self):
        spec = importlib.util.spec_from_file_location('winui_native', Path(__file__).with_name('winui_native.py'))
        native = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(native)
        for triple, platform, external, artifact in [
            ('x86_64-pc-windows-msvc', 'x64', False, 'Eidos.exe'),
            ('aarch64-pc-windows-msvc', 'ARM64', True, 'EidosHost.dll'),
        ]:
            with self.subTest(triple=triple), tempfile.TemporaryDirectory() as directory:
                source = Path(directory).resolve()
                folders = ['native & ui', 'native2']
                for folder in folders:
                    (source / folder).mkdir()
                    (source / folder / 'plugin.cpp').touch()
                config = {'sources': folders, 'entry': 'external' if external else 'standalone'}
                (source / 'eidos-build.json').write_text(json.dumps({'native': config}))
                library = source / 'rust & app.lib'
                with patch.dict(sys.modules, winui_native=native), patch.object(sys, 'platform', 'win32'), \
                     patch.object(build, 'capture', return_value='host: ' + triple), \
                     patch.object(build, 'rust', return_value=library) as rust, \
                     patch.object(subprocess, 'run') as run, patch('builtins.print') as report:
                    build.windows(source)
                rust.assert_called_once_with(source, triple)
                report.assert_called_once_with(source / 'build' / artifact)
                run.assert_called_once_with(['msbuild', 'Eidos.vcxproj', '/restore', '/t:Build',
                                             '/p:Configuration=Release', '/p:Platform=' + platform],
                                            cwd=source, check=True)
                project = ET.parse(source / 'Eidos.vcxproj')
                ns = {'': native.NAMESPACE}
                self.assertEqual(project.findtext('PropertyGroup/EidosExternal', namespaces=ns), str(external).lower())
                packages = {p.get('Include'): p.get('Version') for p in project.findall('ItemGroup/PackageReference', ns)}
                self.assertEqual(packages['Microsoft.WindowsAppSDK'], '2.6.5')
                self.assertEqual(packages['Microsoft.Windows.CppWinRT'], '3.0.260818.1')
                settings = project.find('ItemDefinitionGroup', ns)
                self.assertIn('/utf-8', settings.findtext('ClCompile/AdditionalOptions', namespaces=ns))
                self.assertIn('native & ui', settings.findtext('ClCompile/AdditionalIncludeDirectories', namespaces=ns))
                self.assertIn('rust & app.lib', settings.findtext('Link/AdditionalDependencies', namespaces=ns))
                self.assertIn('eidos.manifest', settings.findtext('Manifest/AdditionalManifestFiles', namespaces=ns))
                self.assertEqual(project.findtext('PropertyGroup/EmbedManifest', namespaces=ns), 'true')
                definitions = settings.findall('ClCompile/PreprocessorDefinitions', ns)
                self.assertTrue(any('EIDOS_EXTERNAL_HOST' in d.text and 'EidosExternal' in d.get('Condition', '') for d in definitions))
                self.assertIn('EidosHost.lib', settings.findtext('Link/ImportLibrary', namespaces=ns))
                files = project.findall('ItemGroup[@Label="NativeSources"]/ClCompile', ns)
                self.assertEqual([Path(f.get('Include')) for f in files], [Path(d) / 'plugin.cpp' for d in folders])
                self.assertEqual(len({f.findtext('ObjectFileName', namespaces=ns) for f in files}), 2)
        with self.assertRaisesRegex(ValueError, 'MSVC'):
            native.build(source, library, [], False, 'x86_64-pc-windows-gnu')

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
            bundle = source / 'Test.app'; (bundle / 'Contents/MacOS').mkdir(parents=True)
            (source / 'main.c').write_text('int main(void) { return 0; }')
            subprocess.run(['xcrun', 'clang', str(source / 'main.c'), '-o', str(bundle / 'Contents/MacOS/Test')], check=True)
            (bundle / 'Contents/Info.plist').write_bytes(plistlib.dumps({'CFBundleIdentifier': 'dev.eidos.signingtest',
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
