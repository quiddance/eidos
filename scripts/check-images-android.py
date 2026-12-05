#!/usr/bin/env python3
"""Run native images accessibility and real Rust callback checks."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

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
if not normal.is_file(): raise SystemExit('Build the normal Image Gallery APK first')
identifier = json.loads((source / 'eidos-build.json').read_text())['identifier']
fixture = source / 'build/images-check-fixture.apk'
if not args.run_only:
  with tempfile.TemporaryDirectory(prefix='eidos-images-') as directory:
    target = Path(directory) / 'generated'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
    for path in (ROOT / 'backends/android').iterdir():
        if path.is_file() and path.name != 'ApplicationNative.java' and path.name != 'AndroidManifest.xml':
            shutil.copy2(path, target / path.name)
    for name in ('ImagesInstrumentation.java',):
        shutil.copy2(ROOT / 'scripts' / name, target / name)
    manifest = target / 'AndroidManifest.xml'
    text = manifest.read_text().replace('</manifest>', f'<instrumentation android:name="dev.eidos.ImagesInstrumentation" android:targetPackage="{identifier}"/></manifest>')
    manifest.write_text(text)
    build = subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'android', str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (source / 'build/images-check-build.log').write_text(build.stdout)
    (source / 'build/images-check-build-terminal.json').write_text(json.dumps({'returncode': build.returncode}))
    print(build.stdout)
    if build.returncode: raise SystemExit(build.returncode)
    shutil.copy2(target / 'build/Eidos.apk', fixture)
if args.build_only: raise SystemExit(0)
if not fixture.is_file(): raise SystemExit('Build the fixture before --run-only')
adb = Path(os.environ['ANDROID_HOME']) / 'platform-tools/adb'
subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(fixture)], check=True)
try:
    try:
        result = subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'instrument', '-w', identifier + '/dev.eidos.ImagesInstrumentation'], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
    except subprocess.TimeoutExpired as error:
        text = error.stdout or ''
        if isinstance(text, bytes): text = text.decode('utf-8', errors='replace')
        (source / 'build/images-check-runtime.log').write_text(text)
        (source / 'build/images-check-terminal.json').write_text(json.dumps({'returncode': 124, 'timed_out': True, 'device': args.device}))
        raise SystemExit(124)
    (source / 'build/images-check-runtime.log').write_text(result.stdout)
    (source / 'build/images-check-terminal.json').write_text(json.dumps({'returncode': result.returncode, 'device': args.device, 'native_images': True}))
    print(result.stdout)
    if result.returncode or 'Eidos images PASS' not in result.stdout: raise SystemExit(1)
finally:
    subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'force-stop', identifier], check=True)
    subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(normal)], check=True)
