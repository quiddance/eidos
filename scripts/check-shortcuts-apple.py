#!/usr/bin/env python3
"""Validate native shortcut and real Rust callbacks in an owned app."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
import signal
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('source', type=Path)
parser.add_argument('--udid')
mode = parser.add_mutually_exclusive_group()
mode.add_argument('--build-only', action='store_true')
mode.add_argument('--run-only', action='store_true')
args = parser.parse_args()
prefix = 'shortcuts-check'
source = args.source.resolve()
output = source / 'build'
normal = output / 'Eidos.app'
fixture = output / (prefix + '-fixture.app')
config = json.loads((source / 'eidos-build.json').read_text())
if not normal.exists(): raise SystemExit('Build the normal application first')
if not args.run_only:
    with tempfile.TemporaryDirectory(prefix='eidos-shortcuts-') as directory:
        target = Path(directory) / 'app'
        shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
        for file in (ROOT / 'backends/apple').glob('*.swift'):
            if file.name != 'ApplicationNative.swift': shutil.copy2(file, target / file.name)
        shutil.copy2(ROOT / 'scripts/ShortcutsCheck.swift', target / 'ShortcutsCheck.swift')
        main = target / 'main.swift'
        text = main.read_text()
        if args.udid:
            marker = '  final class ViewController: UIViewController {'
            if text.count(marker) != 1: raise SystemExit('Missing UIKit view controller')
            text = text.replace(marker, marker + '\n private var shortcutsCheckStarted = false\n override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); guard !shortcutsCheckStarted else { return }; shortcutsCheckStarted = true; Task { @MainActor in do { try await shortcutsCheck(self.host); exit(0) } catch { print(error); exit(1) } } }')
        else:
            marker = '      NSApp.activate(ignoringOtherApps: true)'
            if text.count(marker) != 1: raise SystemExit('Missing owned AppKit activation')
            text = text.replace(marker, marker + '\n      Task { @MainActor in do { try await shortcutsCheck(self.host); exit(0) } catch { print(error); exit(1) } }')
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
        executable = str(fixture / 'Contents/MacOS/Eidos')
        def owned_pids():
            listing = subprocess.check_output(['ps', '-axo', 'pid=,comm='], text=True)
            return [int(line.strip().split(None, 1)[0]) for line in listing.splitlines()
                    if len(line.strip().split(None, 1)) == 2 and line.strip().split(None, 1)[1] == executable]
        if owned_pids(): raise SystemExit('Owned fixture is already running')
        launch_log = output / (prefix + '-launch-' + str(time.time_ns()) + '.log')
        command = ['/usr/bin/open', '-n', '-W', '--stdout', str(launch_log), '--stderr', str(launch_log), str(fixture)]
    try:
        result = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        text, code, timed_out = result.stdout, result.returncode, False
    except subprocess.TimeoutExpired as error:
        text = error.stdout or ''
        if isinstance(text, bytes): text = text.decode('utf-8', errors='replace')
        code, timed_out = 124, True
    if not args.udid:
        text += launch_log.read_text() if launch_log.exists() else ''
        if timed_out:
            for pid in owned_pids(): os.kill(pid, signal.SIGTERM)
        observations = []
        for _ in range(2):
            time.sleep(0.5)
            observations.append({'time': time.time(), 'owned_pids': owned_pids()})
        (output / (prefix + '-owned-retirement.json')).write_text(json.dumps(observations))
        if any(item['owned_pids'] for item in observations): code = code or 1
    (output / (prefix + '-runtime.log')).write_text(text)
    (output / (prefix + '-terminal.json')).write_text(json.dumps({'returncode': code, 'timed_out': timed_out, 'udid': args.udid, 'native_shortcuts': True}))
    print(text)
    if code or 'PASS: native shortcut routing' not in text: raise SystemExit(code or 1)
finally:
    if args.udid:
        subprocess.run(['xcrun', 'simctl', 'terminate', args.udid, config['identifier']], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(['xcrun', 'simctl', 'install', args.udid, str(normal)], check=True)
