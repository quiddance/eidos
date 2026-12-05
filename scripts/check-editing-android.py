#!/usr/bin/env python3
"""Run native editing accessibility and real Rust callback checks."""
import argparse
import json
import hashlib
import signal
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
run_id = str(time.time_ns())
normal = source / 'build/Eidos.apk'
if not normal.is_file(): raise SystemExit('Build the normal Editing Lab APK first')
identifier = json.loads((source / 'eidos-build.json').read_text())['identifier']
fixture = source / 'build/editing-check-fixture.apk'
if not args.run_only:
  with tempfile.TemporaryDirectory(prefix='eidos-editing-') as directory:
    target = Path(directory) / 'generated'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
    for path in (ROOT / 'backends/android').iterdir():
        if path.is_file() and path.name != 'ApplicationNative.java' and path.name != 'AndroidManifest.xml':
            shutil.copy2(path, target / path.name)
    for name in ('EditingInstrumentation.java',):
        shutil.copy2(ROOT / 'scripts' / name, target / name)
    manifest = target / 'AndroidManifest.xml'
    text = manifest.read_text().replace('</manifest>', f'<instrumentation android:name="dev.eidos.EditingInstrumentation" android:targetPackage="{identifier}"/></manifest>')
    manifest.write_text(text)
    log_path = source / f'build/editing-check-build-{run_id}.log'
    receipt_path = source / f'build/editing-check-build-terminal-{run_id}.json'
    receipt = {'returncode': 1, 'started': time.time()}
    build = None
    def stop_group(sig):
        try: os.killpg(build.pid, sig)
        except ProcessLookupError: pass
    def group_members():
        probe = subprocess.run(['ps', '-axo', 'pid=,pgid=,comm='], text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10, check=True)
        return [line.strip() for line in probe.stdout.splitlines() if len(line.split()) >= 2 and line.split()[1] == str(build.pid)]
    with log_path.open('w') as log_file:
        try:
            build = subprocess.Popen([sys.executable, str(ROOT / 'scripts/build.py'), 'android', str(target)], stdout=log_file, stderr=subprocess.STDOUT, start_new_session=True)
            receipt.update(pid=build.pid, pgid=build.pid)
            try:
                receipt['returncode'] = build.wait(timeout=180)
            except subprocess.TimeoutExpired:
                receipt.update(returncode=124, timed_out=True)
                stop_group(signal.SIGTERM)
                try: build.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    stop_group(signal.SIGKILL)
                    build.wait(timeout=10)
            receipt['process_returncode'] = build.returncode
        except Exception as error:
            receipt.update(returncode=1, error=str(error))
        finally:
            if build is not None:
                try:
                    # Also retire surviving compiler children if the driver exited first.
                    if group_members():
                        stop_group(signal.SIGTERM)
                        time.sleep(.3)
                        if group_members(): stop_group(signal.SIGKILL)
                        if build.poll() is None: build.wait(timeout=10)
                    observations = []
                    for _ in range(2):
                        time.sleep(.3)
                        observations.append({'time': time.time(), 'owned': group_members()})
                    retirement = source / f'build/editing-check-build-retirement-{run_id}.json'
                    retirement.write_text(json.dumps(observations, indent=2))
                    receipt['retirement'] = str(retirement)
                    if any(item['owned'] for item in observations): receipt['returncode'] = 1
                except Exception as error:
                    receipt.update(returncode=1, retirement_error=str(error))
            receipt['ended'] = time.time()
            receipt_path.write_text(json.dumps(receipt, indent=2))
    print(log_path.read_text())
    if receipt['returncode']: raise SystemExit(receipt['returncode'])
    if fixture.exists():
        previous = fixture.with_name(f'editing-check-fixture-before-{run_id}.apk')
        shutil.copy2(fixture, previous)
        receipt['previous_fixture'] = {'path': str(previous), 'sha256': hashlib.sha256(previous.read_bytes()).hexdigest()}
    shutil.copy2(target / 'build/Eidos.apk', fixture)
    receipt['fixture_sha256'] = hashlib.sha256(fixture.read_bytes()).hexdigest()
    receipt_path.write_text(json.dumps(receipt, indent=2))

if args.build_only: raise SystemExit(0)
if not fixture.is_file(): raise SystemExit('Build the fixture before --run-only')
adb = Path(os.environ.get('ANDROID_HOME', str(Path.home() / 'Library/Android/sdk'))) / 'platform-tools/adb'
receipt = {'device': args.device, 'returncode': 1, 'pass_marker': False, 'retirement': []}
log = ''
try:
    subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(fixture)], check=True, timeout=60)
    result = subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'instrument', '-w', identifier + '/dev.eidos.EditingInstrumentation'], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
    log = result.stdout
    receipt['launch_returncode'] = result.returncode
    receipt['pass_marker'] = 'Eidos editing PASS' in log and 'Eidos editing FAIL' not in log
    receipt['returncode'] = 0 if result.returncode == 0 and receipt['pass_marker'] else 1
except subprocess.TimeoutExpired as error:
    log = error.stdout or ''
    if isinstance(log, bytes): log = log.decode('utf-8', errors='replace')
    receipt.update(returncode=124, timed_out=True)
except Exception as error:
    receipt['error'] = str(error)
finally:
    try:
        stopped = subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'force-stop', identifier], timeout=15)
        receipt['stop_returncode'] = stopped.returncode
        for _ in range(2):
            probe = subprocess.run([str(adb), '-s', args.device, 'shell', 'pidof', identifier], text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=15)
            receipt['retirement'].append({'time': time.time(), 'returncode': probe.returncode, 'pids': probe.stdout.strip(), 'error': probe.stderr.strip()})
            if probe.returncode not in (0, 1) or probe.stdout.strip() or probe.stderr.strip(): receipt['returncode'] = 1
            time.sleep(.3)
        restored = subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(normal)], timeout=60)
        receipt['normal_restore_returncode'] = restored.returncode
        if stopped.returncode or restored.returncode: receipt['returncode'] = 1
    except Exception as error:
        receipt.update(returncode=1, cleanup_error=str(error))
    (source / f'build/editing-check-runtime-{run_id}.log').write_text(log)
    (source / f'build/editing-check-terminal-{run_id}.json').write_text(json.dumps(receipt, indent=2))
print(log)
raise SystemExit(receipt['returncode'])
