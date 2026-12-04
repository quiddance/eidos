#!/usr/bin/env python3
"""Run the Eidos UI inside an isolated copy of an existing Aven engine bundle."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import plistlib
import shutil

ROOT = Path(__file__).resolve().parents[3]
parser = argparse.ArgumentParser()
parser.add_argument('--engine-app', type=Path, required=True)
parser.add_argument('--bridge-header', type=Path, required=True)
parser.add_argument('--out', type=Path, required=True)
parser.add_argument('--engine-library', type=Path, help='libchrome_dll built with the Eidos Keychain identity patch')
parser.add_argument('--reuse', action='store_true', help='Reuse the existing isolated copy')
parser.add_argument('--build-only', action='store_true')
parser.add_argument('--launch-only', action='store_true')
args = parser.parse_args()
source = args.engine_app.resolve(strict=True)
out = args.out.resolve()
if out == source or source.is_relative_to(out) or out.is_relative_to(source):
    raise SystemExit('Output must be separate from the source bundle')
out.mkdir(parents=True, exist_ok=True)
app = out / 'Aven.app'
if app.exists():
    owned_files = [app / 'Contents/MacOS/Aven', app / 'Contents/Frameworks/libchrome_dll.dylib', app / 'Contents/Frameworks/AvenUI.dylib']
    holders = subprocess.run(['/usr/sbin/lsof', '-t', *map(str, owned_files)], capture_output=True, text=True)
    if holders.stdout.strip():
        raise SystemExit('The isolated browser has live processes; quit it before rebuilding or relaunching')
    if holders.returncode != 1 or holders.stderr.strip():
        raise SystemExit('Could not establish that the isolated browser is retired: ' + holders.stderr.strip())
pid_file = out / 'browser.pid'
if pid_file.exists():
    try:
        os.kill(int(pid_file.read_text().strip()), 0)
    except ProcessLookupError:
        pass
    else:
        raise SystemExit('The recorded browser PID is still alive; quit it before rebuilding or relaunching')
if app.exists() and not args.reuse:
    raise SystemExit('Use --reuse for an existing isolated copy')
if args.launch_only and args.engine_library:
    raise SystemExit('--launch-only cannot replace the engine library')
if args.launch_only and not app.exists():
    raise SystemExit('--launch-only requires an existing copy')

def run(*command, **kwargs):
    subprocess.run([str(x) for x in command], check=True, **kwargs)

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

original = source / 'Contents/Frameworks/AvenUI.dylib'
provenance = {'source_app': str(source), 'source_executable_sha256': digest(source / 'Contents/MacOS/Aven'), 'source_ui_sha256': digest(original),
              'bridge_header_sha256': digest(args.bridge_header), 'source_mutated': False}
if not app.exists():
    run('cp', '-cR', source, app)
# Chromium component builds keep their engine libraries beside the app bundle.
components = sorted(source.parent.glob('*.dylib'))
provenance['component_libraries'] = {p.name: digest(p) for p in components}
for component in components:
    destination = app / 'Contents/Frameworks' / component.name
    if not destination.exists():
        if args.launch_only:
            raise SystemExit('Installed component missing: ' + component.name)
        run('cp', '-c', component, destination)
for path in app.rglob('*'):
    if path.is_symlink() and not path.resolve().is_relative_to(app):
        raise RuntimeError(f'Copied bundle has an external symlink: {path}')
# Reject absolute non-system load commands before launching copied code.
macho = []
for path in app.rglob('*'):
    if path.is_file() and not path.is_symlink():
        with path.open('rb') as file: magic = file.read(4)
        if magic in (b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe', b'\xca\xfe\xba\xbf'):
            macho.append(path)
# otool interprets parentheses in helper names as archive-member syntax.
with tempfile.TemporaryDirectory(prefix='macho-', dir=out) as temporary:
    aliases = []
    for index, path in enumerate(macho):
        alias = Path(temporary) / str(index)
        alias.symlink_to(path)
        aliases.append(alias)
    alias_targets = {str(alias): path for alias, path in zip(aliases, macho)}
    for offset in range(0, len(aliases), 100):
        listing = subprocess.check_output(['otool', '-L', *map(str, aliases[offset:offset + 100])], text=True)
        current = None
        for line in listing.splitlines():
            if not line.startswith('\t'):
                current = alias_targets.get(line.removesuffix(':'))
                continue
            dependency = line.strip().split(' (compatibility')[0]
            if current is not None and current.suffix == '.dylib' and dependency == str(current):
                continue  # otool also lists the library's own install name.
            if dependency.startswith('/') and not dependency.startswith(('/System/Library/', '/usr/lib/')):
                raise RuntimeError(f'Non-system absolute dependency escapes copy: {dependency}')
for relative in ['Contents/Frameworks/AvenUI.dylib', 'Contents/MacOS/Aven', 'Contents/Info.plist', 'Contents/_CodeSignature/CodeResources']:
    origin, copied = source / relative, app / relative
    if origin.exists() and copied.exists() and os.path.samefile(origin, copied):
        raise RuntimeError('Engine copy must not use hard links: ' + relative)
for component in components:
    if os.path.samefile(component, app / 'Contents/Frameworks' / component.name):
        raise RuntimeError('Component copy must not use hard links: ' + component.name)
env = dict(os.environ, CARGO_NET_OFFLINE='true')
private_home = out / 'home'
private_home.mkdir(exist_ok=True)
env['CFFIXED_USER_HOME'] = str(private_home)
replacement = app / 'Contents/Frameworks/AvenUI.dylib'
engine_library = app / 'Contents/Frameworks/libchrome_dll.dylib'
if args.engine_library:
    library_source = args.engine_library.resolve(strict=True)
    receipt = json.loads((library_source.parent / 'result.json').read_text())
    if receipt != {'compile': 0, 'link': 0, 'inputs_unchanged': True}:
        raise SystemExit('The isolated engine build did not pass')
    shutil.copyfile(library_source, engine_library)
    run('codesign', '--force', '--sign', '-', engine_library)
    provenance['eidos_keychain_library_sha256'] = digest(engine_library)
    provenance['engine_build_plan_sha256'] = digest(library_source.parent / 'plan.json')
    provenance['engine_build_result'] = receipt
else:
    saved = json.loads((out / 'provenance.json').read_text()) if (out / 'provenance.json').exists() else {}
    expected = saved.get('eidos_keychain_library_sha256')
    if not expected or digest(engine_library) != expected:
        raise SystemExit('Build and supply --engine-library with the Eidos Keychain identity before launching this browser')
    provenance['eidos_keychain_library_sha256'] = expected
    provenance['engine_build_plan_sha256'] = saved.get('engine_build_plan_sha256')
    provenance['engine_build_result'] = saved.get('engine_build_result')
pages = app / 'Contents/Resources/browser-pages'
if not args.launch_only:
    pages.mkdir(parents=True, exist_ok=True)
    for fixture in (ROOT / 'examples/rust-browser/pages').glob('*.html'):
        shutil.copyfile(fixture, pages / fixture.name)
env['EIDOS_EXPERIMENT_PAGES'] = str(pages)
if not args.launch_only:
    temporary_build = tempfile.TemporaryDirectory(prefix='browser-build-', dir=out)
    generated = Path(temporary_build.name) / 'generated'
    run('cargo', 'run', '-q', '-p', 'eidos-cli', '--', 'build', ROOT / 'examples/rust-browser', '--target', 'macos', '--out', generated, cwd=ROOT, env=env)
    run('python3', ROOT / 'scripts/build.py', 'macos', generated, env=env)
    module = out / 'AvenBridge'
    module.mkdir(exist_ok=True)
    (module / 'AvenBridge.h').write_bytes(args.bridge_header.read_bytes())
    (module / 'module.modulemap').write_text('module AvenBridge { header "AvenBridge.h" export * }\n')
    run('xcrun', 'swiftc', '-emit-library', '-module-cache-path', out / 'module-cache', '-I', module,
        '-I', generated / 'build', '-import-objc-header', generated / 'eidos_ui.h',
        ROOT / 'experiments/chromium/macos/AvenUI.swift', ROOT / 'experiments/chromium/macos/BrowserProtocol.swift', generated / 'build/libEidosHost.a',
        '-framework', 'AppKit', '-Xlinker', '-install_name', '-Xlinker', '@rpath/AvenUI.dylib', '-o', replacement)
    run('xcrun', 'clang', '-O2', '-Wall', '-Wextra', '-Werror', ROOT / 'experiments/chromium/macos/launcher.c', '-o', app / 'Contents/MacOS/EidosLauncher')
    info_path = app / 'Contents/Info.plist'
    info = plistlib.loads(info_path.read_bytes())
    info.pop('CFBundleURLTypes', None)
    info['CFBundleExecutable'] = 'EidosLauncher'
    info['CFBundleIdentifier'] = 'dev.eidos.browser.chromium'
    info['CFBundleName'] = 'Eidos Chromium Browser'
    info['CFBundleDisplayName'] = 'Eidos Chromium Browser'
    info_path.write_bytes(plistlib.dumps(info))
    run('codesign', '--force', '--sign', '-', replacement)
    run('codesign', '--force', '--sign', '-', '--identifier', 'dev.eidos.browser.chromium.engine', app / 'Contents/MacOS/Aven')
    run('codesign', '--force', '--sign', '-', '--identifier', 'dev.eidos.browser.chromium', app)
    temporary_build.cleanup()
provenance['source_ui_unchanged'] = digest(original) == provenance['source_ui_sha256']
provenance['source_executable_unchanged'] = digest(source / 'Contents/MacOS/Aven') == provenance['source_executable_sha256']
provenance['replacement_ui_sha256'] = digest(replacement)
(out / 'provenance.json').write_text(json.dumps(provenance, indent=2) + '\n')
if not provenance['source_ui_unchanged'] or not provenance['source_executable_unchanged']:
    raise RuntimeError('Source engine UI changed during build')
if args.build_only:
    print(app)
    raise SystemExit(0)
with (out / 'engine.log').open('w') as log:
    process = subprocess.Popen([str(app / 'Contents/MacOS/EidosLauncher')], env=env, stdout=log, stderr=log, start_new_session=True)
    (out / 'browser.pid').write_text(str(process.pid) + '\n')
    print(f'Eidos Chromium Browser PID {process.pid}', flush=True)
    code = process.wait()
(out / 'exit.json').write_text(json.dumps({'engine_exit_code': code, 'shutdown_status': 'clean' if code == 0 else 'failed'}) + '\n')
raise SystemExit(code)
