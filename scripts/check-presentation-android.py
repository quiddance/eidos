#!/usr/bin/env python3
"""Run native presentation accessibility and real Rust callback checks."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('source', type=Path)
parser.add_argument('device', nargs='?')
mode = parser.add_mutually_exclusive_group()
mode.add_argument('--build-only', action='store_true')
mode.add_argument('--run-only', action='store_true')
args = parser.parse_args()
if not args.build_only and not args.device: parser.error('device is required to run the fixture')
source = args.source.resolve()
normal = source / 'build/Eidos.apk'
if not normal.is_file(): raise SystemExit('Build the normal Presentation Lab APK first')
identifier = json.loads((source / 'eidos-build.json').read_text())['identifier']
fixture = source / 'build/presentations-check-fixture.apk'
if not args.run_only:
  with tempfile.TemporaryDirectory(prefix='eidos-presentations-') as directory:
    target = Path(directory) / 'generated'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
    for path in (ROOT / 'backends/android').iterdir():
        if path.is_file() and path.name != 'ApplicationNative.java' and path.name != 'AndroidManifest.xml':
            shutil.copy2(path, target / path.name)
    for name in ('PresentationInstrumentation.java',):
        shutil.copy2(ROOT / 'scripts' / name, target / name)
    manifest = target / 'AndroidManifest.xml'
    text = manifest.read_text().replace('</manifest>', f'<instrumentation android:name="dev.eidos.PresentationInstrumentation" android:targetPackage="{identifier}"/></manifest>')
    manifest.write_text(text)
    build = subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'android', str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (source / 'build/presentations-check-build.log').write_text(build.stdout)
    (source / 'build/presentations-check-build-terminal.json').write_text(json.dumps({'returncode': build.returncode}))
    print(build.stdout)
    if build.returncode: raise SystemExit(build.returncode)
    shutil.copy2(target / 'build/Eidos.apk', fixture)
if args.build_only: raise SystemExit(0)
if not fixture.is_file(): raise SystemExit('Build the fixture before --run-only')
adb = Path(os.environ['ANDROID_HOME']) / 'platform-tools/adb'
receipt = {'device': args.device, 'returncode': 1, 'pass_marker': False}
try:
    subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(fixture)], check=True)
    try:
        result = subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'instrument', '-w', identifier + '/dev.eidos.PresentationInstrumentation'], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        text = result.stdout
        passed = 'Eidos presentation PASS' in text
        receipt.update(launch_returncode=result.returncode, pass_marker=passed, returncode=result.returncode or (0 if passed else 1), native_presentations=passed)
    except subprocess.TimeoutExpired as error:
        text = error.stdout or ''
        if isinstance(text, bytes): text = text.decode('utf-8', errors='replace')
        receipt.update(returncode=124, timed_out=True)
    (source / 'build/presentations-check-runtime.log').write_text(text)
    print(text)
finally:
    stopped = subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'force-stop', identifier])
    receipt['force_stop_returncode'] = stopped.returncode
    restored = subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(normal)])
    receipt['normal_restore_returncode'] = restored.returncode
    receipt['owned_retirement'] = []
    for _ in range(2):
        status = subprocess.run([str(adb), '-s', args.device, 'shell', 'pidof', identifier], capture_output=True, text=True)
        receipt['owned_retirement'].append({'time': time.time(), 'package': identifier, 'pids': status.stdout.strip(), 'returncode': status.returncode})
        time.sleep(.5)
    if stopped.returncode or restored.returncode or any(item['pids'] or item['returncode'] not in (0,1) for item in receipt['owned_retirement']):
        receipt['returncode'] = receipt['returncode'] or 1
    (source / 'build/presentations-check-terminal.json').write_text(json.dumps(receipt, indent=2))
raise SystemExit(receipt['returncode'])
