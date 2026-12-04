#!/usr/bin/env python3
"""Run the Eidos UI inside an isolated copy of an existing Aven engine bundle."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import signal
import time
import tempfile

ROOT = Path(__file__).resolve().parents[3]
parser = argparse.ArgumentParser()
parser.add_argument('--engine-app', type=Path, required=True)
parser.add_argument('--bridge-header', type=Path, required=True)
parser.add_argument('--out', type=Path, required=True)
args = parser.parse_args()
source = args.engine_app.resolve(strict=True)
out = args.out.resolve()
out.mkdir(parents=True, exist_ok=True)
app = out / 'Aven.app'
if app.exists():
    raise SystemExit('Output copy already exists; choose a fresh --out directory')

def run(*command, **kwargs):
    subprocess.run([str(x) for x in command], check=True, **kwargs)

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

original = source / 'Contents/Frameworks/AvenUI.dylib'
provenance = {'source_app': str(source), 'source_executable_sha256': digest(source / 'Contents/MacOS/Aven'), 'source_ui_sha256': digest(original),
              'bridge_header_sha256': digest(args.bridge_header), 'source_mutated': False}
run('cp', '-cR', source, app)
# Chromium component builds keep their engine libraries beside the app bundle.
components = sorted(source.parent.glob('*.dylib'))
provenance['component_libraries'] = {p.name: digest(p) for p in components}
for component in components:
    destination = app / 'Contents/Frameworks' / component.name
    if not destination.exists(): run('cp', '-c', component, destination)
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
    for offset in range(0, len(aliases), 100):
        listing = subprocess.check_output(['otool', '-L', *map(str, aliases[offset:offset + 100])], text=True)
        for line in listing.splitlines():
            if not line.startswith('\t'): continue
            dependency = line.strip().split(' (compatibility')[0]
            if dependency.startswith('/') and not dependency.startswith(('/System/Library/', '/usr/lib/')):
                raise RuntimeError(f'Non-system absolute dependency escapes copy: {dependency}')
if original.stat().st_ino == (app / 'Contents/Frameworks/AvenUI.dylib').stat().st_ino:
    raise RuntimeError('Engine copy must not use hard links')
generated = out / 'generated'
env = dict(os.environ, CARGO_NET_OFFLINE='true')
private_home = out / 'home'
private_home.mkdir()
env['CFFIXED_USER_HOME'] = str(private_home)
run('cargo', 'run', '-q', '-p', 'eidos-cli', '--', 'build', ROOT / 'experiments/chromium/macos/app', '--target', 'macos', '--out', generated, cwd=ROOT, env=env)
run('python3', ROOT / 'scripts/build.py', 'macos', generated, env=env)
module = out / 'AvenBridge'
module.mkdir()
(module / 'AvenBridge.h').write_bytes(args.bridge_header.read_bytes())
(module / 'module.modulemap').write_text('module AvenBridge { header "AvenBridge.h" export * }\n')
replacement = app / 'Contents/Frameworks/AvenUI.dylib'
run('xcrun', 'swiftc', '-emit-library', '-module-cache-path', out / 'module-cache', '-I', module,
    '-I', generated / 'build', '-import-objc-header', generated / 'eidos_ui.h',
    ROOT / 'experiments/chromium/macos/AvenUI.swift', generated / 'build/libEidosHost.a',
    '-framework', 'AppKit', '-o', replacement)
run('codesign', '--force', '--sign', '-', replacement)
run('codesign', '--force', '--sign', '-', app)
result = out / 'result.json'
env['EIDOS_EXPERIMENT_RESULT'] = str(result)
pages = out / 'pages'
pages.mkdir()
(pages / 'first.html').write_text('<title>Eidos Chromium One</title><h1>Full Chromium in Eidos</h1><input aria-label="Chromium input">')
(pages / 'second.html').write_text('<title>Eidos Chromium Two</title><h1>Navigation from an Eidos button</h1>')
env['EIDOS_EXPERIMENT_PAGES'] = str(pages)
process = None
try:
    with (out / 'engine.log').open('w') as log:
        process = subprocess.Popen([str(app / 'Contents/MacOS/Aven'), '--user-data-dir=' + str(out / 'profile'), '--no-first-run'], env=env, stdout=log, stderr=log, start_new_session=True)
        deadline = time.monotonic() + 45
        while not result.exists() and process.poll() is None and time.monotonic() < deadline:
            time.sleep(0.1)
        if not result.exists(): raise RuntimeError('Engine did not produce a result; inspect engine.log')
finally:
    if process is not None:
        try: process.wait(timeout=20)
        except subprocess.TimeoutExpired: pass
        try: os.killpg(process.pid, signal.SIGTERM)
        except ProcessLookupError: pass
        try: process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
    provenance['source_ui_unchanged'] = digest(original) == provenance['source_ui_sha256']
    provenance['replacement_ui_sha256'] = digest(replacement)
    (out / 'provenance.json').write_text(json.dumps(provenance, indent=2) + '\n')
if not provenance['source_ui_unchanged']:
    raise RuntimeError('Source engine UI changed during experiment')
data = json.loads(result.read_text())
data['navigation_success'] = data['success']
data['engine_exit_code'] = process.returncode
data['shutdown_status'] = 'clean' if process.returncode == 0 else 'failed_or_forced'
data['success'] = data['navigation_success'] and process.returncode == 0
result.write_text(json.dumps(data, indent=2) + '\n')
print(result.read_text())
if not data['success']:
    raise SystemExit('Chromium/Eidos integration did not complete')
