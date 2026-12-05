#!/usr/bin/env python3
"""Run native interaction accessibility and real Rust callback checks."""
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
if not normal.is_file(): raise SystemExit('Build the normal Interaction Lab APK first')
identifier = json.loads((source / 'eidos-build.json').read_text())['identifier']
fixture = source / 'build/interactions-check-fixture.apk'
if not args.run_only:
  with tempfile.TemporaryDirectory(prefix='eidos-interactions-') as directory:
    target = Path(directory) / 'generated'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
    for path in (ROOT / 'backends/android').iterdir():
        if path.is_file() and path.name != 'ApplicationNative.java' and path.name != 'AndroidManifest.xml':
            shutil.copy2(path, target / path.name)
    for name in ('InteractionsInstrumentation.java',):
        shutil.copy2(ROOT / 'scripts' / name, target / name)
    manifest = target / 'AndroidManifest.xml'
    text = manifest.read_text().replace('</manifest>', f'<instrumentation android:name="dev.eidos.InteractionsInstrumentation" android:targetPackage="{identifier}"/></manifest>')
    manifest.write_text(text)
    build = subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'android', str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (source / 'build/interactions-check-build.log').write_text(build.stdout)
    (source / 'build/interactions-check-build-terminal.json').write_text(json.dumps({'returncode': build.returncode}))
    print(build.stdout)
    if build.returncode: raise SystemExit(build.returncode)
    shutil.copy2(target / 'build/Eidos.apk', fixture)
if args.build_only: raise SystemExit(0)
if not fixture.is_file(): raise SystemExit('Build the fixture before --run-only')
adb = Path(os.environ.get('ANDROID_HOME', str(Path.home() / 'Library/Android/sdk'))) / 'platform-tools/adb'
subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(fixture)], check=True)
try:
    try:
        result = subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'instrument', '-w', identifier + '/dev.eidos.InteractionsInstrumentation'], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
    except subprocess.TimeoutExpired as error:
        text = error.stdout or ''
        if isinstance(text, bytes): text = text.decode('utf-8', errors='replace')
        (source / 'build/interactions-check-runtime.log').write_text(text)
        (source / 'build/interactions-check-terminal.json').write_text(json.dumps({'returncode': 124, 'timed_out': True, 'device': args.device}))
        raise SystemExit(124)
    (source / 'build/interactions-check-runtime.log').write_text(result.stdout)
    (source / 'build/interactions-check-terminal.json').write_text(json.dumps({'launch_returncode': result.returncode, 'pass_marker': 'Eidos interactions PASS' in result.stdout, 'returncode': result.returncode or (0 if 'Eidos interactions PASS' in result.stdout else 1), 'device': args.device, 'native_interactions': True}))
    print(result.stdout)
    if result.returncode or 'Eidos interactions PASS' not in result.stdout: raise SystemExit(1)
finally:
    stopped = subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'force-stop', identifier], text=True, capture_output=True)
    observations = []
    for _ in range(2):
        probe = subprocess.run([str(adb), '-s', args.device, 'shell', 'pidof', identifier], text=True, capture_output=True)
        observations.append({'time': time.time(), 'pids': probe.stdout.strip(), 'returncode': probe.returncode})
        time.sleep(1)
    restored = subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(normal)], text=True, capture_output=True)
    receipt_path = source / 'build/interactions-check-terminal.json'
    receipt = json.loads(receipt_path.read_text()) if receipt_path.exists() else {'returncode': 1}
    receipt.update({'force_stop_returncode': stopped.returncode, 'owned_process_observations': observations, 'normal_restore_returncode': restored.returncode, 'normal_restore_output': restored.stdout + restored.stderr})
    if stopped.returncode or restored.returncode or any(item['pids'] for item in observations): receipt['returncode'] = 1
    receipt_path.write_text(json.dumps(receipt, indent=2))
    if receipt['returncode']: raise SystemExit(receipt['returncode'])
