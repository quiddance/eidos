#!/usr/bin/env python3
"""Build an Eidos generated native application."""
import argparse
import json
import re
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]

def run(*args, **kwargs):
    subprocess.run([str(a) for a in args], check=True, **kwargs)

def capture(*args):
    return subprocess.check_output([str(a) for a in args], text=True).strip()

def rust(target):
    run('cargo', 'build', '--manifest-path', ROOT / 'Cargo.toml', '-p', 'eidos-runtime', '--release', '--target', target)
    return Path(os.environ.get('CARGO_TARGET_DIR', ROOT / 'target')).resolve() / target / 'release' / ('eidos_runtime.lib' if 'msvc' in target else 'libeidos_runtime.a')

def apple(source, target):
    simulator = target in ('ios-simulator', 'ipados-simulator')
    mobile = target != 'macos'
    sdk = 'iphonesimulator' if simulator else 'iphoneos' if mobile else 'macosx'
    triple = 'aarch64-apple-ios-sim' if simulator else 'aarch64-apple-ios' if mobile else ('aarch64-apple-darwin' if platform.machine() == 'arm64' else 'x86_64-apple-darwin')
    swift_triple = 'arm64-apple-ios16.0-simulator' if simulator else 'arm64-apple-ios16.0' if mobile else ('arm64-apple-macosx13.0' if platform.machine() == 'arm64' else 'x86_64-apple-macosx13.0')
    library = rust(triple)
    sdk_path = capture('xcrun', '--sdk', sdk, '--show-sdk-path')
    build = source / 'build'; build.mkdir(exist_ok=True)
    run('xcrun', '--sdk', sdk, 'clang', '-O2', '-target', swift_triple, '-isysroot', sdk_path, '-I', ROOT / 'include', '-c', source / 'generated_app.c', '-o', build / 'generated_app.o')
    bundle = build / 'Eidos.app'; bundle.mkdir(exist_ok=True)
    executable = bundle / 'Eidos'
    run('xcrun', '--sdk', sdk, 'swiftc', '-O', '-module-cache-path', build / 'module-cache', '-target', swift_triple, '-sdk', sdk_path, '-I', ROOT / 'include', '-import-objc-header', source / 'generated_app.h', source / 'main.swift', source / 'GeneratedApp.swift', build / 'generated_app.o', library, '-framework', 'UIKit' if mobile else 'AppKit', '-o', executable)
    import plistlib
    metadata = json.loads((source / 'eidos-build.json').read_text())
    info = dict(CFBundleIdentifier=metadata['identifier'], CFBundleName=metadata['title'], CFBundleExecutable='Eidos', CFBundlePackageType='APPL', CFBundleVersion='1', CFBundleShortVersionString='1.0')
    if mobile:
        info.update(LSRequiresIPhoneOS=True, MinimumOSVersion='16.0', UIDeviceFamily=[1, 2], UILaunchScreen={})
    with (bundle / 'Info.plist').open('wb') as output: plistlib.dump(info, output)
    if not mobile or simulator: run('codesign', '--force', '--sign', '-', bundle)
    print(bundle)

def linux(source):
    triple = capture('rustc', '-vV').split('host: ')[1].splitlines()[0]
    library = rust(triple); build = source / 'build'; build.mkdir(exist_ok=True)
    import shlex
    flags = shlex.split(capture('pkg-config', '--cflags', '--libs', 'gtk4'))
    run('cc', '-O2', '-std=c11', '-Wall', '-Wextra', '-I', ROOT / 'include', '-I', source, source / 'main.c', source / 'generated_ui.c', source / 'generated_app.c', library, *flags, '-ldl', '-lpthread', '-lm', '-o', build / 'eidos')
    print(build / 'eidos')

def windows(source):
    triple = capture('rustc', '-vV').split('host: ')[1].splitlines()[0]
    library = rust(triple); build = source / 'build'; build.mkdir(exist_ok=True)
    run('cl', '/O2', '/nologo', '/std:c++17', '/EHsc', '/DUNICODE', '/D_UNICODE', '/I' + str(ROOT / 'include'), '/I' + str(source), source / 'main.cpp', source / 'generated_ui.cpp', source / 'generated_app.c', library, 'user32.lib', 'gdi32.lib', 'advapi32.lib', 'userenv.lib', 'ws2_32.lib', 'ntdll.lib', 'bcrypt.lib', 'synchronization.lib', 'ole32.lib', 'oleacc.lib', 'uuid.lib', 'shell32.lib', '/link', '/SUBSYSTEM:WINDOWS', '/OUT:' + str(build / 'Eidos.exe'), cwd=build)
    print(build / 'Eidos.exe')

def latest(directory):
    return max(directory.iterdir(), key=lambda p: tuple(int(n) for n in re.findall(r"\d+", p.name)))

def android(source):
    sdk = Path(os.environ.get('ANDROID_HOME', Path.home() / 'Library/Android/sdk'))
    ndk = Path(os.environ['ANDROID_NDK_HOME']) if os.environ.get('ANDROID_NDK_HOME') else latest(sdk / 'ndk')
    host = 'darwin-x86_64' if sys.platform == 'darwin' else 'linux-x86_64'
    toolchain = ndk / 'toolchains/llvm/prebuilt' / host / 'bin'
    clang = toolchain / 'aarch64-linux-android26-clang'
    os.environ['CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER'] = str(clang)
    library = rust('aarch64-linux-android')
    build = source / 'build'; build.mkdir(exist_ok=True)
    libdir = build / 'lib/arm64-v8a'; libdir.mkdir(parents=True, exist_ok=True)
    run(clang, '-O2', '-shared', '-fPIC', '-I', ROOT / 'include', '-I', source, source / 'bridge.c', source / 'generated_app.c', library, '-ldl', '-llog', '-lm', '-o', libdir / 'libeidos_app.so')
    tools = latest(sdk / 'build-tools')
    android_jar = latest(sdk / 'platforms') / 'android.jar'
    classes = build / 'classes'; classes.mkdir(exist_ok=True)
    run('javac', '-source', '8', '-target', '8', '-classpath', android_jar, '-d', classes, source / 'EidosHost.java', source / 'GeneratedApp.java')
    run(tools / 'd8', '--lib', android_jar, '--min-api', '26', '--output', build, *classes.rglob('*.class'))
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
    args = parser.parse_args(); source = args.source.resolve()
    if not (source / 'generated_app.c').is_file(): parser.error('source must be an Eidos generated app directory')
    metadata = json.loads((source / 'eidos-build.json').read_text())
    generated_target = metadata['target']
    requested_target = args.target.removesuffix('-simulator')
    if generated_target != requested_target and {generated_target, requested_target} != {'ios', 'ipados'}:
        parser.error(f'generated target {generated_target} does not match {args.target}')
    if args.target in ('linux','windows','android'): globals()[args.target](source)
    else: apple(source, args.target)

if __name__ == '__main__': main()
