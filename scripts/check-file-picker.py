#!/usr/bin/env python3
"""Exercise only owned macOS panels; --build-only and --run-only separate CPU/UI slots."""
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
parser.add_argument('--close-only', action='store_true', help='Check native cancellation/close without attempting AX selection')
mode = parser.add_mutually_exclusive_group()
mode.add_argument('--build-only', action='store_true')
mode.add_argument('--run-only', action='store_true')
args = parser.parse_args()
source = args.source.resolve()
output = source / 'build'
fixture = output / 'picker-fixture.app'
if not (output / 'Eidos.app').is_dir(): raise SystemExit('Build normal File Workbench first')
if not args.run_only:
    with tempfile.TemporaryDirectory(prefix='eidos-picker-build-') as directory:
        target = Path(directory) / 'generated'
        shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
        for path in (ROOT / 'backends/apple').glob('*.swift'):
            if path.name != 'ApplicationNative.swift': shutil.copy2(path, target / path.name)
        shutil.copy2(ROOT / 'scripts/FilePickerCheck.swift', target / 'FilePickerCheck.swift')
        main = target / 'main.swift'
        marker = '      NSApp.activate(ignoringOtherApps: true)'
        text = main.read_text()
        if text.count(marker) != 1: raise SystemExit('Missing owned AppKit launch hook')
        text = text.replace(marker, marker + '\n      Task { @MainActor in do { try await filePickerCheck(self.host); self.host.close(); exit(0) } catch { print("PICKER_UNVERIFIED: \\(error)"); fflush(stdout); self.host.close(); exit(2) } }')
        main.write_text(text)
        build = subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'macos', str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        (output / 'picker-check-build.log').write_text(build.stdout)
        (output / 'picker-check-build-terminal.json').write_text(json.dumps({'returncode': build.returncode}))
        print(build.stdout)
        if build.returncode: raise SystemExit(build.returncode)
        if fixture.exists(): shutil.rmtree(fixture)
        shutil.copytree(target / 'build/Eidos.app', fixture)
if args.build_only: raise SystemExit(0)
if not fixture.is_dir(): raise SystemExit('Build the picker fixture before --run-only')
with tempfile.TemporaryDirectory(prefix='eidos-owned-picker-') as directory:
    owned = Path(directory)
    input_file = owned / 'owned-input.bin'
    expected = bytes(range(256)) * 16
    input_file.write_bytes(expected)
    export_dir = owned / 'export'; export_dir.mkdir()
    output_file = export_dir / 'owned-export.bin'
    environment = os.environ.copy()
    environment.update(EIDOS_PICKER_INPUT=str(input_file), EIDOS_PICKER_EXPORT_DIRECTORY=str(export_dir), EIDOS_PICKER_EXPORT_NAME=output_file.name, EIDOS_PICKER_CLOSE_ONLY="1" if args.close_only else "0")
    try:
        result = subprocess.run([str(fixture / 'Contents/MacOS/Eidos')], env=environment, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        text, code, timed_out = result.stdout, result.returncode, False
    except subprocess.TimeoutExpired as error:
        text = error.stdout or ''
        if isinstance(text, bytes): text = text.decode('utf-8', errors='replace')
        code, timed_out = 124, True
    (output / 'picker-check-runtime.log').write_text(text); print(text)
    matched = output_file.is_file() and output_file.read_bytes() == expected
    receipt = {'returncode': code, 'timed_out': timed_out, 'actual_picker': not args.close_only and code == 0 and matched, 'close_only': args.close_only,
               'export_bytes_match': matched, 'scope': 'own process AX and owned panel native events only; runner-owned files'}
    (output / 'picker-check-terminal.json').write_text(json.dumps(receipt, indent=2))
    if code: raise SystemExit(code)
    if not args.close_only and not matched: raise SystemExit('Exported owned bytes did not match')
