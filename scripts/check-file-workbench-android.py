#!/usr/bin/env python3
"""Run owned-file I/O and real Rust callback checks; never open a system picker."""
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
parser.add_argument('device')
args = parser.parse_args()
source = args.source.resolve()
normal = source / 'build/Eidos.apk'
if not normal.is_file(): raise SystemExit('Build the normal File Workbench APK first')
identifier = json.loads((source / 'eidos-build.json').read_text())['identifier']
adb = Path(os.environ['ANDROID_HOME']) / 'platform-tools/adb'
with tempfile.TemporaryDirectory(prefix='eidos-file-workbench-') as directory:
    target = Path(directory) / 'generated'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
    for path in (ROOT / 'backends/android').iterdir():
        if path.is_file() and path.name != 'ApplicationNative.java' and path.name != 'AndroidManifest.xml':
            shutil.copy2(path, target / path.name)
    for name in ('FileDialogsCheck.java', 'FileWorkbenchInstrumentation.java'):
        shutil.copy2(ROOT / 'scripts' / name, target / name)
    bridge = target / 'bridge.c'
    bridge.write_text(bridge.read_text() + '\n' + (ROOT / 'scripts/FileWorkbenchFixture.c').read_text())
    manifest = target / 'AndroidManifest.xml'
    text = manifest.read_text().replace('</manifest>', f'<instrumentation android:name="dev.eidos.FileWorkbenchInstrumentation" android:targetPackage="{identifier}"/></manifest>')
    manifest.write_text(text)
    build = subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'android', str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (source / 'build/file-check-build.log').write_text(build.stdout)
    print(build.stdout)
    if build.returncode: raise SystemExit(build.returncode)
    subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(target / 'build/Eidos.apk')], check=True)
    try:
        result = subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'instrument', '-w', identifier + '/dev.eidos.FileWorkbenchInstrumentation'], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        (source / 'build/file-check-runtime.log').write_text(result.stdout)
        (source / 'build/file-check-terminal.json').write_text(json.dumps({'returncode': result.returncode, 'device': args.device, 'picker_selection': 'unverified'}))
        print(result.stdout)
        if result.returncode or 'Eidos files PASS' not in result.stdout: raise SystemExit(1)
    finally:
        subprocess.run([str(adb), '-s', args.device, 'shell', 'am', 'force-stop', identifier], check=True)
        subprocess.run([str(adb), '-s', args.device, 'install', '-r', str(normal)], check=True)
