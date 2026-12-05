#!/usr/bin/env python3
"""Validate native editing, pickers and splits through real Rust callbacks in an owned app."""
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
prefix = 'editing-check'
source = args.source.resolve()
output = source / 'build'
normal = output / 'Eidos.app'
fixture = output / (prefix + '-fixture.app')
config = json.loads((source / 'eidos-build.json').read_text())
if not normal.exists(): raise SystemExit('Build the normal application first')
archive = output / ('editing-evidence-' + str(time.time_ns()))
old = [item for item in output.glob(prefix + '*') if item.is_file() or (not args.run_only and item == fixture)]
if old:
    archive.mkdir()
    for item in old: shutil.move(str(item), archive / item.name)

if not args.run_only:
    with tempfile.TemporaryDirectory(prefix='eidos-editing-') as directory:
        target = Path(directory) / 'app'
        shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
        for file in (ROOT / 'backends/apple').glob('*.swift'):
            if file.name != 'ApplicationNative.swift': shutil.copy2(file, target / file.name)
        shutil.copy2(ROOT / 'scripts/EditingCheck.swift', target / 'EditingCheck.swift')
        main = target / 'main.swift'
        text = main.read_text()
        if args.udid:
            marker = '  final class ViewController: UIViewController {'
            if text.count(marker) != 1: raise SystemExit('Missing UIKit view controller')
            text = text.replace(marker, marker + '\n private var editingCheckStarted = false\n override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); guard !editingCheckStarted, eidos_ui_window_token(self.host.app) == 0 else { return }; editingCheckStarted = true; Task { @MainActor in await editingCheckCandidate(self.host) } }')
        else:
            marker = '      NSApp.activate(ignoringOtherApps: true)'
            if text.count(marker) != 1: raise SystemExit('Missing owned AppKit activation')
            text = text.replace(marker, marker + '\n      Task { @MainActor in do { try await editingLabCheck(self.host); exit(0) } catch { print(error); exit(1) } }')
        if not args.udid:
            text = text.replace("NativeWindows.standaloneTermination = true", "NativeWindows.standaloneTermination = false")
            text = text.replace('func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { NativeWindows.mayTerminateAfterLastWindowClosed }', 'func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { false }')
        main.write_text(text)
        started = time.time()
        build = subprocess.Popen([sys.executable, str(ROOT / 'scripts/build.py'), 'ios-simulator' if args.udid else 'macos', str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
        timed_out = False
        try:
            build_text, _ = build.communicate(timeout=180)
        except subprocess.TimeoutExpired:
            timed_out = True
            os.killpg(build.pid, signal.SIGTERM)
            try: build_text, _ = build.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(build.pid, signal.SIGKILL)
                build_text, _ = build.communicate(timeout=5)
        code = 124 if timed_out else build.returncode
        (output / (prefix + '-build.log')).write_text(build_text)
        (output / (prefix + '-build-terminal.json')).write_text(json.dumps({'pid': build.pid, 'group': build.pid, 'started': started, 'ended': time.time(), 'returncode': code, 'timed_out': timed_out}))
        print(build_text)
        if code: raise SystemExit(code)
        if fixture.exists(): shutil.rmtree(fixture)
        shutil.copytree(target / 'build/Eidos.app', fixture)
if args.build_only: raise SystemExit(0)
if not fixture.exists(): raise SystemExit('Build the fixture before --run-only')
receipt = {}
owned_executable = None
try:
    if args.udid:
        subprocess.run(['xcrun', 'simctl', 'terminate', args.udid, config['identifier']], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=30)
        subprocess.run(['xcrun', 'simctl', 'install', args.udid, str(fixture)], check=True, timeout=60)
        container = subprocess.check_output(['xcrun', 'simctl', 'get_app_container', args.udid, config['identifier'], 'app'], text=True, timeout=30).strip()
        owned_executable = str(Path(container) / 'Eidos')
        command = ['xcrun', 'simctl', 'launch', '--console', args.udid, config['identifier']]
    else:
        executable = str(fixture / 'Contents/MacOS/Eidos')
        def owned_pids():
            listing = subprocess.check_output(['ps', '-axo', 'pid=,comm='], text=True, timeout=10)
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
    passed = 'PASS: native editing fixture' in text and 'EDITING FAIL' not in text
    receipt.update(launch_returncode=code, pass_marker=passed, returncode=code or (0 if passed else 1), timed_out=timed_out, udid=args.udid, native_editing=passed)
    print(text)
    if receipt['returncode']: raise SystemExit(receipt['returncode'])
finally:
    if args.udid:
        subprocess.run(['xcrun', 'simctl', 'terminate', args.udid, config['identifier']], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=30)
        restored = subprocess.run(['xcrun', 'simctl', 'install', args.udid, str(normal)], timeout=60)
        receipt['normal_restore_returncode'] = restored.returncode
        receipt['owned_retirement'] = []
        for _ in range(2):
            rows = subprocess.check_output(['ps', '-axo', 'pid=,comm='], text=True, timeout=10).splitlines()
            owned = [row for row in rows if len(parts := row.strip().split(None, 1)) == 2 and parts[1] == owned_executable]
            receipt['owned_retirement'].append({'time': time.time(), 'owned': owned})
            time.sleep(.5)
        if restored.returncode or any(item['owned'] for item in receipt['owned_retirement']):
            receipt['returncode'] = receipt.get('returncode') or 1
    receipt.setdefault('returncode', 1)
    (output / (prefix + '-terminal.json')).write_text(json.dumps(receipt, indent=2))
    if receipt['returncode']: raise SystemExit(receipt['returncode'])
