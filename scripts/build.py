#!/usr/bin/env python3
"""Build an Eidos generated native application."""
import argparse
from contextvars import ContextVar
import hashlib
import json
import re
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
gallery_receiver = ContextVar('gallery_receiver', default=None)

def run(*args, **kwargs):
    subprocess.run([str(a) for a in args], check=True, **kwargs)

def capture(*args):
    return subprocess.check_output([str(a) for a in args], text=True, encoding='utf-8').strip()

def metadata(source):
    return json.loads((source / 'eidos-build.json').read_text(encoding='utf-8'))

def rust(source, target, env=None):
    config = metadata(source)
    target_dir = Path(os.environ.get('CARGO_TARGET_DIR', ROOT / 'target')).resolve()
    manifest = Path(config['cargo_manifest'])
    if not manifest.is_absolute(): manifest = ROOT / manifest
    name = config['cargo_library']
    features = []
    if receiver := gallery_receiver.get():
        name = 'eidos_gallery_link'
        config['cargo_package'] = 'eidos-gallery-link'
        manifest = ROOT / 'crates/eidos-gallery-link/Cargo.toml'
        features = ['--features', 'device']
        env = {**(os.environ if env is None else env), **receiver}
    args = ('cargo', 'build', '--manifest-path', manifest, '-p', config['cargo_package'], '--lib',
            '--release', *features, '--target', target, '--target-dir', target_dir)
    library = target_dir / target / 'release' / (name + '.lib' if 'msvc' in target else 'lib' + name + '.a')
    if not receiver:
        run(*args, env=env)
        return library

    # Two watches can target the same triple with different ports and keys.
    # Snapshot under a lock so the native linker always gets this session's archive.
    import fcntl
    target_dir.mkdir(parents=True, exist_ok=True)
    with (target_dir / f'.gallery-{target}.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        run(*args, env=env)
        return shutil.copyfile(library, source / library.name)

def native_config(source):
    return metadata(source).get('native', {}) if (source / 'eidos-build.json').exists() else {}

def native_sources(source, target):
    config = native_config(source)
    allowed = {'apple': {'.swift', '.c', '.cpp', '.m', '.mm'},
               'linux': {'.c', '.cpp'}, 'windows': {'.c', '.cpp'},
               'android': {'.c', '.cpp', '.java'}}[target]
    files = []
    for relative in config.get('sources', []):
        directory = (source / relative).resolve()
        if not directory.is_relative_to(source.resolve()) or not directory.is_dir():
            raise ValueError('native source directory escapes generated project or is missing')
        for path in sorted(directory.rglob('*')):
            if path.is_file() and path.suffix in {'.swift', '.c', '.cpp', '.m', '.mm', '.java'}:
                if path.suffix not in allowed:
                    raise ValueError(f'{path.suffix} native sources are unsupported on {target}')
                files.append(path)
    return files

def native_includes(source):
    return [arg for relative in native_config(source).get('sources', []) for arg in ('-I', str(package_file(source, relative)))]

def registration(source, target):
    init = native_config(source).get('init')
    if init and (not re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*(?:\.[A-Za-z_][A-Za-z_0-9]*)*', init)
                 or target != 'android' and '.' in init):
        raise ValueError('invalid native registration method')
    if target == 'apple':
        path = source / 'ApplicationNative.swift'
        body = f'{init}(registry)' if init else ''
        text = f'func registerApplicationExtensions(_ registry: EidosNativeRegistry) {{ {body} }}\n'
    elif target == 'android':
        path = source / 'ApplicationNative.java'
        body = f'{init}(registry);' if init else ''
        text = f'package dev.eidos; public final class ApplicationNative {{ public static void register(EidosNativeRegistry registry) {{ {body} }} }}\n'
    else:
        path = source / 'ApplicationNative.h'
        declaration = f'extern void {init}(EidosNativeRegistry *);\n' if init else ''
        body = f'{init}(registry);' if init else '(void)registry;'
        text = '#pragma once\n#include "native_extensions.h"\n' + declaration + f'static inline void eidos_register_application_extensions(EidosNativeRegistry *registry) {{ {body} }}\n'
    path.write_text(text, encoding='utf-8')
    return path

def package_file(source, relative):
    path = (source / relative).resolve()
    if not path.is_relative_to(source.resolve()):
        raise ValueError('packaging asset escapes generated project')
    return path

def provision_allows(grant, requested):
    import fnmatch
    if isinstance(requested, list):
        return isinstance(grant, list) and all(any(provision_allows(g, r) for g in grant) for r in requested)
    if isinstance(requested, dict):
        return isinstance(grant, dict) and all(k in grant and provision_allows(grant[k], v) for k, v in requested.items())
    if isinstance(grant, str) and isinstance(requested, str):
        return fnmatch.fnmatchcase(requested, grant)
    return type(grant) is type(requested) and grant == requested

def validate_profile(profile, identifier, entitlements, mobile):
    import datetime
    import fnmatch
    expiry = profile.get('ExpirationDate')
    if not isinstance(expiry, datetime.datetime) or expiry.replace(tzinfo=datetime.timezone.utc) <= datetime.datetime.now(datetime.timezone.utc):
        raise ValueError('provisioning profile is expired or has no expiry')
    if ('iOS' if mobile else 'OSX') not in profile.get('Platform', []):
        raise ValueError('provisioning profile platform does not match target')
    grants = profile.get('Entitlements', {})
    pattern = grants.get('application-identifier', grants.get('com.apple.application-identifier', ''))
    prefixes = profile.get('ApplicationIdentifierPrefix', [])
    if not pattern or not any(fnmatch.fnmatchcase(prefix + '.' + identifier, pattern) for prefix in prefixes):
        raise ValueError('provisioning profile application identifier does not match bundle')
    teams = profile.get('TeamIdentifier', [])
    if not teams or grants.get('com.apple.developer.team-identifier') not in teams:
        raise ValueError('provisioning profile team identifier is inconsistent')
    provisioned = {key: value for key, value in entitlements.items()
                   if key in grants or key.startswith('com.apple.developer.')
                   or key in ('application-identifier', 'com.apple.application-identifier', 'keychain-access-groups', 'com.apple.security.application-groups')}
    if not provision_allows(grants, provisioned):
        raise ValueError('requested entitlements are not granted by provisioning profile')
    return teams

def apple_settings(source, mobile=False, simulator=False):
    import plistlib
    settings = metadata(source).get('apple', {})
    for key in ('CFBundleIdentifier', 'CFBundleExecutable', 'CFBundleName', 'CFBundlePackageType'):
        if key in settings.get('info_plist', {}): raise ValueError(f'reserved Info.plist key: {key}')
    signing = [settings.get(k) for k in ('entitlements', 'provisioning_profile', 'signing_identity')]
    if mobile and not simulator and any(signing) and not all(signing[1:]):
        raise ValueError('device signing requires identity and issued provisioning profile before compilation')
    if settings.get('provisioning_profile') and not settings.get('signing_identity'):
        raise ValueError('provisioning profile requires signing identity')
    if settings.get('extensions') and not mobile:
        raise ValueError('prebuilt extension embedding currently supports iOS/iPadOS bundles only')
    # Validate before invoking compilers or signing tools.
    plistlib.dumps(settings.get('info_plist', {}))
    entitlements = {}
    if settings.get('entitlements'):
        with package_file(source, settings['entitlements']).open('rb') as file:
            entitlements = plistlib.load(file)
        if not isinstance(entitlements, dict): raise ValueError('entitlements plist must be a dictionary')
    if settings.get('provisioning_profile'):
        if settings.get('signing_identity') == '-': raise ValueError('issued profile cannot use ad-hoc signing')
        profile = plistlib.loads(subprocess.check_output(['security', 'cms', '-D', '-i', str(package_file(source, settings['provisioning_profile']))]))
        settings['_profile_teams'] = validate_profile(profile, metadata(source)['identifier'], entitlements, mobile)
        if mobile and not simulator:
            settings['_profile'] = profile
            settings['_device_entitlements'] = device_entitlements(profile, metadata(source)['identifier'], entitlements)
    for extension in settings.get('extensions', []):
        path = package_file(source, extension)
        if path.suffix != '.appex' or not (path / 'Info.plist').is_file():
            raise ValueError('embedded extension must be a complete .appex bundle')
        with (path / 'Info.plist').open('rb') as file: info = plistlib.load(file)
        if not info.get('CFBundleIdentifier', '').startswith(metadata(source)['identifier'] + '.'):
            raise ValueError('extension bundle identifier must be nested under parent identifier')
        expected = 'iPhoneSimulator' if simulator else 'iPhoneOS'
        if expected not in info.get('CFBundleSupportedPlatforms', []):
            raise ValueError('extension platform does not match Apple target')
        executable = info.get('CFBundleExecutable', '')
        if not executable or Path(executable).name != executable:
            raise ValueError('invalid extension executable')
        if 'arm64' not in capture('lipo', '-archs', path / executable).split():
            raise ValueError('extension requires arm64 architecture')
        run('codesign', '--verify', '--strict', path)
    return settings

def device_entitlements(profile, identifier, requested):
    # A wildcard in a profile authorizes a concrete app ID in the signature.
    grants = profile['Entitlements']
    prefix = grants.get('application-identifier', '').split('.', 1)[0]
    if not prefix or prefix not in profile.get('ApplicationIdentifierPrefix', []):
        raise ValueError('iOS profile is missing a valid application-identifier prefix')
    required = {'application-identifier': f'{prefix}.{identifier}',
                'com.apple.developer.team-identifier': grants['com.apple.developer.team-identifier']}
    for key, value in required.items():
        if requested.get(key, value) != value:
            raise ValueError(f'{key} must match the profile and bundle ID ({value})')
    return {**requested, **required}

def sign_apple(source, bundle, settings, mobile, simulator):
    identity = settings.get('signing_identity')
    profile = settings.get('provisioning_profile')
    entitlements = settings.get('entitlements')
    if mobile and not simulator and not (identity and profile):
        if entitlements: raise ValueError('device entitlements require a signing identity and issued provisioning profile')
        return
    if profile:
        shutil.copy2(package_file(source, profile), bundle / ('embedded.mobileprovision' if mobile else 'Contents/embedded.provisionprofile'))
    if mobile and not simulator and '_device_entitlements' in settings:
        import plistlib
        entitlements = bundle.parent / 'Eidos.device.entitlements'
        entitlements.write_bytes(plistlib.dumps(settings['_device_entitlements']))
    command = ['codesign', '--force', '--sign', identity or '-']
    if entitlements: command += ['--entitlements', package_file(source, entitlements)]
    run(*command, bundle)
    run('codesign', '--verify', '--strict', bundle)
    if profile or settings.get('extensions'):
        detail = subprocess.check_output(['codesign', '--display', '--verbose=4', str(bundle)], stderr=subprocess.STDOUT, text=True)
        team = re.search(r'^TeamIdentifier=(.+)$', detail, re.MULTILINE)
        if profile and (not team or team.group(1) not in settings.get('_profile_teams', [])):
            raise ValueError('signed bundle team does not match provisioning profile')
        for extension in settings.get('extensions', []):
            ext_detail = subprocess.check_output(['codesign', '--display', '--verbose=4', str(package_file(source, extension))], stderr=subprocess.STDOUT, text=True)
            ext_team = re.search(r'^TeamIdentifier=(.+)$', ext_detail, re.MULTILINE)
            if not team or not ext_team or team.group(1) != ext_team.group(1):
                raise ValueError('embedded extension signing team must match parent')
    if entitlements:
        import plistlib
        signed = plistlib.loads(subprocess.check_output(['codesign', '--display', '--entitlements', ':-', str(bundle)]))
        with package_file(source, entitlements).open('rb') as file: requested = plistlib.load(file)
        if any(signed.get(key) != value for key, value in requested.items()):
            raise ValueError('signed bundle does not preserve requested entitlements')

def check_swift_objects(directory, sdk, sdk_path, triple, sources, header, build):
    # Example paths change on every build. Match generated source names and contents,
    # including the registration stub and the bridge used by the Swift compiler.
    include = ROOT / 'include'
    inputs = [(path.name, path) for path in [*sources, header]]
    inputs.extend((str(path.relative_to(ROOT)), path) for path in sorted(include.rglob('*')) if path.is_file())
    files = [(name, hashlib.sha256(path.read_bytes()).hexdigest()) for name, path in inputs]
    key = hashlib.sha256(json.dumps([sdk, sdk_path, triple, files]).encode()).hexdigest()
    folder = Path(directory) / key
    objects = [folder / f'{index}.o' for index in range(len(sources))]
    if not all(path.is_file() and path.stat().st_size for path in objects):
        folder.mkdir(parents=True, exist_ok=True)
        output_map = folder / 'outputs.json'
        outputs = {str(src): {'object': str(obj)} for src, obj in zip(sources, objects)}
        output_map.write_text(json.dumps(outputs), encoding='utf-8')
        run('xcrun', '--sdk', sdk, 'swiftc', '-O', '-c', '-module-name', 'Eidos',
            '-output-file-map', output_map, '-module-cache-path', build / 'module-cache',
            '-target', triple, '-sdk', sdk_path, '-I', include, '-import-objc-header', header, *sources)
    return objects

def apple(source, target, *, watch=False, check_objects=None):
    native = native_config(source)
    external = native.get('entry') == 'external'
    registration(source, 'apple')
    extra = native_sources(source, 'apple')
    simulator = target in ('ios-simulator', 'ipados-simulator')
    mobile = target != 'macos'
    settings = apple_settings(source, mobile, simulator)
    sdk = 'iphonesimulator' if simulator else 'iphoneos' if mobile else 'macosx'
    triple = 'aarch64-apple-ios-sim' if simulator else 'aarch64-apple-ios' if mobile else ('aarch64-apple-darwin' if platform.machine() == 'arm64' else 'x86_64-apple-darwin')
    swift_triple = 'arm64-apple-ios16.0-simulator' if simulator else 'arm64-apple-ios16.0' if mobile else ('arm64-apple-macosx13.0' if platform.machine() == 'arm64' else 'x86_64-apple-macosx13.0')
    if watch:
        extra.append(source / 'StoryLoader.c')
    libraries = [] if watch else [rust(source, triple)]
    sdk_path = capture('xcrun', '--sdk', sdk, '--show-sdk-path')
    build = source / 'build'; build.mkdir(exist_ok=True)
    swift_sources = sorted(source.glob('*.swift')) + [p for p in extra if p.suffix == '.swift']
    if external: swift_sources = [p for p in swift_sources if p.name != 'main.swift']
    objects = []
    for index, path in enumerate(p for p in extra if p.suffix != '.swift'):
        obj = build / f'native-{index}.o'
        run('xcrun', '--sdk', sdk, 'clang++' if path.suffix in ('.cpp', '.mm') else 'clang', '-O2', '-fPIC', '-target', swift_triple, '-isysroot', sdk_path, '-I', source, *native_includes(source), '-c', path, '-o', obj)
        objects.append(obj)
    bridge_header = source / 'eidos_ui.h'
    bundle = build / 'Eidos.app'
    if not external:
        if not mobile and ((bundle / 'Eidos').exists() or (bundle / 'Info.plist').exists()):
            for legacy in ('Eidos', 'Info.plist'):
                (bundle / legacy).unlink(missing_ok=True)
            signature = bundle / '_CodeSignature'
            if signature.is_dir(): shutil.rmtree(signature)
        (bundle if mobile else bundle / 'Contents/MacOS').mkdir(parents=True, exist_ok=True)
    executable = bundle / ('Eidos' if mobile else 'Contents/MacOS/Eidos')
    bridge = ['-import-objc-header', bridge_header]
    if watch: bridge += ['-D', 'EIDOS_STORY_WATCH']
    if external:
        executable = build / 'libEidosHost.a'
        shutil.copy2(bridge_header, build / 'eidos_ui.h')
        (build / 'module.modulemap').write_text('module EidosBridge { header "eidos_ui.h" export * }\n')
        bridge = ['-I', build, '-Xfrontend', '-import-module', '-Xfrontend', 'EidosBridge']
    # Only the example checker supplies a fresh directory scoped to this target run.
    if (check_objects is not None and (simulator or not mobile) and not watch and not external
            and not extra and not native.get('sources') and not native.get('init')):
        objects = check_swift_objects(check_objects, sdk, sdk_path, swift_triple, swift_sources, bridge_header, build)
        run('xcrun', '--sdk', sdk, 'swiftc', '-O', '-target', swift_triple, '-sdk', sdk_path,
            *objects, *libraries, '-framework', 'UIKit' if mobile else 'AppKit', '-o', executable)
    else:
        run('xcrun', '--sdk', sdk, 'swiftc', '-Onone' if watch else '-O', '-module-cache-path', build / 'module-cache', '-target', swift_triple, '-sdk', sdk_path, '-I', ROOT / 'include', *bridge, *native_includes(source), *(['-emit-library', '-static', '-emit-module', '-module-name', 'EidosHost', '-emit-module-path', build / 'EidosHost.swiftmodule'] if external else []), *swift_sources, *objects, *libraries, *(['-lc++'] if any(path.suffix in ('.cpp', '.mm') for path in extra) else []), '-framework', 'UIKit' if mobile else 'AppKit', '-o', executable)
    if external:
        print(executable)
        return
    import plistlib
    config = metadata(source)
    info = dict(CFBundleIdentifier=config['identifier'], CFBundleName=config['title'], CFBundleExecutable='Eidos', CFBundlePackageType='APPL', CFBundleVersion='1', CFBundleShortVersionString='1.0')
    if mobile:
        info.update(LSRequiresIPhoneOS=True, MinimumOSVersion='16.0', UIDeviceFamily=[1, 2], UILaunchScreen={}, UIApplicationSceneManifest={'UIApplicationSupportsMultipleScenes': True, 'UISceneConfigurations': {'UIWindowSceneSessionRoleApplication': [{'UISceneConfigurationName': 'Eidos', 'UISceneDelegateClassName': 'Eidos.EidosSceneDelegate'}]}})
    info.update(settings.get('info_plist', {}))
    for extension in settings.get('extensions', []):
        path = package_file(source, extension)
        plugin = bundle / 'PlugIns' / path.name
        plugin.parent.mkdir(exist_ok=True)
        shutil.copytree(path, plugin, dirs_exist_ok=True, symlinks=True)
    with (bundle / ('Info.plist' if mobile else 'Contents/Info.plist')).open('wb') as output: plistlib.dump(info, output)
    sign_apple(source, bundle, settings, mobile, simulator)
    print(bundle)

def linux(source, *, watch=False):
    triple = capture('rustc', '-vV').split('host: ')[1].splitlines()[0]
    libraries = [] if watch else [rust(source, triple)]
    build = source / 'build'; build.mkdir(exist_ok=True)
    import shlex
    flags = shlex.split(capture('pkg-config', '--cflags', '--libs', 'gtk4'))
    extra = native_sources(source, 'linux')
    if watch: extra.append(source / 'StoryLoader.c')
    registration(source, 'linux')
    external = native_config(source).get('entry') == 'external'
    objects = []
    for index, path in enumerate([source / 'main.c', *extra]):
        obj = build / f'native-{index}.o'
        run('c++' if path.suffix == '.cpp' else 'cc', '-O2', '-fPIC', '-Wall', '-Wextra',
            *(['-DEIDOS_EXTERNAL_HOST'] if external else []), '-I', ROOT / 'include', '-I', source,
            *native_includes(source), *flags, '-c', path, '-o', obj)
        objects.append(obj)
    executable = build / ('libEidosHost.so' if external else 'eidos')
    run('c++' if any(p.suffix == '.cpp' for p in extra) else 'cc',
        *(['-shared'] if external else []), *objects, *libraries, *flags, '-ldl', '-lpthread', '-lm', '-o', executable)
    print(executable)

def windows(source, *, watch=False):
    extra = native_sources(source, 'windows')
    if watch: extra.append(source / 'StoryLoader.c')
    registration(source, 'windows')
    external = native_config(source).get('entry') == 'external'
    build = source / 'build'
    build.mkdir(exist_ok=True)
    if sys.platform == 'win32':
        import winui_native
        triple = capture('rustc', '-vV').split('host: ')[1].splitlines()[0]
        print(winui_native.build(source, None if watch else rust(source, triple), extra, external, triple))
        return
    from winui import Arm64
    sdk = Arm64()
    libraries = [] if watch else [rust(source, 'aarch64-pc-windows-msvc', env=sdk.rust_env())]
    executable = build / ('EidosHost.dll' if external else 'Eidos.exe')
    includes = [source, *(package_file(source, path) for path in native_config(source).get('sources', []))]
    objects = []
    for i, path in enumerate([source / 'main.cpp', *extra]):
        obj = build / ('EidosHost.obj' if i == 0 else f'native-{i}.obj')
        sdk.compile(path, obj, includes, ['EIDOS_EXTERNAL_HOST'] if external else [])
        objects.append(obj)
    sdk.link(executable, [*objects, *libraries])
    print(executable)

def latest(directory):
    return max(directory.iterdir(), key=lambda p: tuple(int(n) for n in re.findall(r"\d+", p.name)))

def android(source):
    sdk = Path(os.environ.get('ANDROID_HOME', Path.home() / 'Library/Android/sdk'))
    ndk = Path(os.environ['ANDROID_NDK_HOME']) if os.environ.get('ANDROID_NDK_HOME') else latest(sdk / 'ndk')
    host = 'darwin-x86_64' if sys.platform == 'darwin' else 'linux-x86_64'
    toolchain = ndk / 'toolchains/llvm/prebuilt' / host / 'bin'
    clang = toolchain / 'aarch64-linux-android26-clang'
    os.environ['CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER'] = str(clang)
    extra = native_sources(source, 'android')
    registration(source, 'android')
    external = native_config(source).get('entry') == 'external'
    library = rust(source, 'aarch64-linux-android')
    build = source / 'build'; build.mkdir(exist_ok=True)
    libdir = build / 'lib/arm64-v8a'; libdir.mkdir(parents=True, exist_ok=True)
    objects = []
    cpp = any(p.suffix == '.cpp' for p in extra)
    for index, path in enumerate([source / 'bridge.c', *[p for p in extra if p.suffix in ('.c', '.cpp')]]):
        obj = build / f'native-{index}.o'
        compiler = toolchain / ('aarch64-linux-android26-clang++' if path.suffix == '.cpp' else 'aarch64-linux-android26-clang')
        run(compiler, '-O2', '-fPIC', '-I', ROOT / 'include', '-I', source, *native_includes(source), '-c', path, '-o', obj)
        objects.append(obj)
    linker = toolchain / ('aarch64-linux-android26-clang++' if cpp else 'aarch64-linux-android26-clang')
    run(linker, '-O2', '-shared', *(['-static-libstdc++'] if cpp else []), *objects, library, '-ldl', '-llog', '-lm', '-o', libdir / 'libeidos_app.so')
    tools = latest(sdk / 'build-tools')
    android_jar = latest(sdk / 'platforms') / 'android.jar'
    classes = build / 'classes'; classes.mkdir(exist_ok=True)
    run('javac', '-source', '8', '-target', '8', '-classpath', android_jar, '-d', classes, *sorted(source.glob('*.java')), *[p for p in extra if p.suffix == '.java'])
    if external:
        run('jar', 'cf', build / 'classes.jar', '-C', classes, '.')
        import zipfile
        package = build / 'EidosHost-sources.zip'
        with zipfile.ZipFile(package, 'w') as archive:
            for path in sorted(source.rglob('*')):
                if path.is_file() and build not in path.parents:
                    archive.write(path, 'source/' + path.relative_to(source).as_posix())
            archive.write(build / 'classes.jar', 'classes.jar')
            archive.write(libdir / 'libeidos_app.so', 'jni/arm64-v8a/libeidos_app.so')
        print(package)
        return
    run(tools / 'd8' , '--lib', android_jar, '--min-api', '26', '--output', build, *classes.rglob('*.class'))
    apk = build / 'Eidos.apk'
    resources = build / 'resources.zip'
    run(tools / 'aapt2', 'compile', '--dir', source / 'res', '-o', resources)
    run(tools / 'aapt2', 'link', '-I', android_jar, '--manifest', source / 'AndroidManifest.xml', resources, '-o', apk)
    import zipfile
    with zipfile.ZipFile(apk, 'a') as output:
        output.write(build / 'classes.dex', 'classes.dex')
        output.write(libdir / 'libeidos_app.so', 'lib/arm64-v8a/libeidos_app.so')
    aligned = build / 'Eidos-aligned.apk'
    run(tools / 'zipalign', '-f', '-p', '4', apk, aligned)
    key = ROOT / 'target/android-debug.keystore'
    key.parent.mkdir(parents=True, exist_ok=True)
    if not key.exists(): run('keytool', '-genkeypair', '-keystore', key, '-storepass', 'android', '-keypass', 'android', '-alias', 'androiddebugkey', '-dname', 'CN=Android Debug', '-keyalg', 'RSA', '-validity', '10000')
    run(tools / 'apksigner', 'sign', '--ks', key, '--ks-pass', 'pass:android', '--out', apk, aligned)
    print(apk)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=['macos','ios','ipados','ios-simulator','ipados-simulator','linux','windows','android'])
    parser.add_argument('source', type=Path)
    parser.add_argument('--check-objects', type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args(); source = args.source.resolve()
    if not (source / 'eidos-build.json').is_file(): parser.error('source must be an Eidos generated app directory')
    config = metadata(source)
    generated_target = config['target']
    requested_target = args.target.removesuffix('-simulator')
    if generated_target != requested_target and {generated_target, requested_target} != {'ios', 'ipados'}:
        parser.error(f'generated target {generated_target} does not match {args.target}')
    if args.target in ('linux','windows','android'): globals()[args.target](source)
    else: apple(source, args.target, check_objects=args.check_objects)

if __name__ == '__main__': main()
