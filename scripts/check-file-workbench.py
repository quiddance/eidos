#!/usr/bin/env python3
"""Validate owned I/O and callbacks; optional UIKit picker uses injected selection."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('source', type=Path)
parser.add_argument('--udid')
parser.add_argument('--uikit-dismissal', action='store_true', help='Show owned UIKit picker and inject its delegate selection; not actual Files selection')
mode = parser.add_mutually_exclusive_group()
mode.add_argument('--build-only', action='store_true')
mode.add_argument('--run-only', action='store_true')
args = parser.parse_args()
if args.uikit_dismissal and not args.udid: parser.error('--uikit-dismissal requires --udid')
prefix = 'file-ui-check' if args.uikit_dismissal else 'file-check'
source = args.source.resolve()
output = source / 'build'
normal = output / 'Eidos.app'
fixture = output / (prefix + '-fixture.app')
config = json.loads((source / 'eidos-build.json').read_text())
if not normal.exists(): raise SystemExit('Build the normal application first')
if not args.run_only:
    with tempfile.TemporaryDirectory(prefix='eidos-file-workbench-') as directory:
        target = Path(directory) / 'app'
        shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
        for file in (ROOT / 'backends/apple').glob('*.swift'):
            if file.name != 'ApplicationNative.swift': shutil.copy2(file, target / file.name)
        shutil.copy2(ROOT / 'scripts/FileDialogsCheck.swift', target / 'FileDialogsCheck.swift')
        main = target / 'main.swift'
        text = main.read_text()
        if args.udid:
            marker = '  final class ViewController: UIViewController {'
            if text.count(marker) != 1: raise SystemExit('Missing UIKit view controller')
            text = text.replace(marker, marker + '\n private var fileCheckStarted = false\n override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); guard !fileCheckStarted else { return }; fileCheckStarted = true; Task { @MainActor in do { try await fileWorkbenchCheck(self.host); exit(0) } catch { print(error); exit(1) } } }')
        else:
            text, count = re.subn(r'  let application = NSApplication.shared.*?  application.run\(\)',
                lambda _: '  let application = NSApplication.shared\n  let host = EidosHost()\n  Task { @MainActor in do { try await fileWorkbenchCheck(host); exit(0) } catch { print(error); exit(1) } }\n  application.run()', text, flags=re.DOTALL)
            if count != 1: raise SystemExit('Missing AppKit entry point')
        if args.uikit_dismissal:
            text = text.replace('try await fileWorkbenchCheck(self.host)', 'try await fileDialogDismissalCheck(self.host); try await fileWorkbenchCheck(self.host)')
        main.write_text(text)
        build = subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'ios-simulator' if args.udid else 'macos', str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        (output / (prefix + '-build.log')).write_text(build.stdout)
        (output / (prefix + '-build-terminal.json')).write_text(json.dumps({'returncode': build.returncode}))
        print(build.stdout)
        if build.returncode: raise SystemExit(build.returncode)
        if fixture.exists(): shutil.rmtree(fixture)
        shutil.copytree(target / 'build/Eidos.app', fixture)
if args.build_only: raise SystemExit(0)
if not fixture.exists(): raise SystemExit('Build the fixture before --run-only')
try:
    if args.udid:
        subprocess.run(['xcrun', 'simctl', 'terminate', args.udid, config['identifier']], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(['xcrun', 'simctl', 'install', args.udid, str(fixture)], check=True)
        command = ['xcrun', 'simctl', 'launch', '--console', args.udid, config['identifier']]
    else:
        command = [str(fixture / 'Contents/MacOS/Eidos')]
    try:
        result = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        text, code, timed_out = result.stdout, result.returncode, False
    except subprocess.TimeoutExpired as error:
        text = error.stdout or ''
        if isinstance(text, bytes): text = text.decode('utf-8', errors='replace')
        code, timed_out = 124, True
    (output / (prefix + '-runtime.log')).write_text(text)
    (output / (prefix + '-terminal.json')).write_text(json.dumps({'returncode': code, 'timed_out': timed_out, 'udid': args.udid, 'injected_uikit_selection': args.uikit_dismissal, 'actual_picker_selection': 'unverified'}))
    print(text)
    if code or 'PASS: File Workbench real Rust UI callbacks' not in text: raise SystemExit(code or 1)
finally:
    if args.udid:
        subprocess.run(['xcrun', 'simctl', 'terminate', args.udid, config['identifier']], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(['xcrun', 'simctl', 'install', args.udid, str(normal)], check=True)
