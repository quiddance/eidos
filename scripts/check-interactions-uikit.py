#!/usr/bin/env python3
"""Build or run app-scoped native multi-touch XCTest against the normal Interaction Lab."""
import argparse
import json
import hashlib
import plistlib
import os
from pathlib import Path
import shutil
import signal
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('udid')
parser.add_argument('--output', type=Path, default=ROOT / 'build/interactions-uikit')
mode = parser.add_mutually_exclusive_group(required=True)
mode.add_argument('--build-only', action='store_true')
mode.add_argument('--run-only', action='store_true')
args = parser.parse_args()
output = args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
project = output / 'InteractionsUITests.xcodeproj'
if args.build_only:
    project.mkdir(exist_ok=True)
    shutil.copy2(ROOT / 'scripts/UIKitInteractionsTests.pbxproj', project / 'project.pbxproj')
    fixture_source = (ROOT / 'scripts/UIKitInteractionsTests.swift').read_bytes()
    fixture_digest = hashlib.sha256(fixture_source).hexdigest()
    (output / 'UIKitInteractionsTests.swift').write_bytes(fixture_source + ('\nlet eidosFixtureSourceDigest = "' + fixture_digest + '"\n').encode())
manifest_path = output / 'verified-build.json'
def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()
def bind_build():
    plans = list((output / 'DerivedData/Build/Products').glob('InteractionsUITests_*.xctestrun'))
    if len(plans) != 1: raise RuntimeError('Expected exactly one built InteractionsUITests test plan')
    plan = plans[0].resolve()
    data = plistlib.loads(plan.read_bytes())
    targets = [target for config in data['TestConfigurations'] for target in config['TestTargets']]
    if len(targets) != 1: raise RuntimeError('Expected exactly one owned test target')
    runner = Path(targets[0]['TestHostPath'].replace('__TESTROOT__', str(plan.parent))).resolve()
    if targets[0]['TestHostBundleIdentifier'] != 'dev.eidos.interactiontests.xctrunner':
        raise RuntimeError('Unexpected test runner identifier')
    copied = output / 'UIKitInteractionsTests.swift'
    source = ROOT / 'scripts/UIKitInteractionsTests.swift'
    expected_copy = source.read_bytes() + ('\nlet eidosFixtureSourceDigest = "' + digest(source) + '"\n').encode()
    if copied.read_bytes() != expected_copy: raise RuntimeError('Copied XCTest source differs from current fixture and build marker')
    binaries = [runner / 'InteractionsUITests-Runner', runner / 'PlugIns/InteractionsUITests.xctest/InteractionsUITests']
    if digest(source).encode() not in binaries[1].read_bytes(): raise RuntimeError('Built test binary lacks exact source digest marker')
    manifest = {'source': str(source), 'source_sha256': digest(source), 'copied_source_sha256': digest(copied),
        'xctestrun': str(plan), 'xctestrun_sha256': digest(plan), 'runner': str(runner),
        'binaries': {str(path.relative_to(runner)): digest(path) for path in binaries}}
    manifest_path.write_text(json.dumps(manifest, indent=2))
    return manifest
manifest = None
if args.run_only:
    manifest = json.loads(manifest_path.read_text())
    if digest(manifest['source']) != manifest['source_sha256'] or digest(manifest['xctestrun']) != manifest['xctestrun_sha256']:
        raise SystemExit('XCTest source or test plan changed after the bound build')
    for relative, expected in manifest['binaries'].items():
        if digest(Path(manifest['runner']) / relative) != expected: raise SystemExit('Built XCTest runner changed')
receipt_dir = output / (('build-' if args.build_only else 'runtime-') + str(time.time_ns()))
receipt_dir.mkdir()
command = ['xcodebuild', 'build-for-testing', '-project', str(project), '-scheme', 'InteractionsUITests', '-derivedDataPath', str(output / 'DerivedData')] if args.build_only else ['xcodebuild', 'test-without-building', '-xctestrun', manifest['xctestrun']]
command += ['-destination', 'platform=iOS Simulator,id=' + args.udid, '-resultBundlePath', str(receipt_dir / 'result.xcresult')]
if args.build_only: command += ['CODE_SIGNING_ALLOWED=NO']
started = time.time()
process = None
status = 1
cleanup = []
observations = []
installed_verification = None
runtime_marker = None
provenance_error = None
def cleanup_run(command):
    try:
        return subprocess.run(command, capture_output=True, text=True, timeout=15)
    except subprocess.TimeoutExpired:
        return subprocess.CompletedProcess(command, 124, '', 'Owned cleanup probe timed out')
with (receipt_dir / 'output.log').open('w') as log:
    try:
        if args.run_only:
            subprocess.run(['xcrun', 'simctl', 'terminate', args.udid, 'dev.eidos.interactiontests.xctrunner'], stdout=log, stderr=subprocess.STDOUT, timeout=15)
            install = subprocess.run(['xcrun', 'simctl', 'install', args.udid, manifest['runner']], stdout=log, stderr=subprocess.STDOUT, timeout=90)
            if install.returncode: raise RuntimeError('Owned XCTest runner installation failed')
            container = subprocess.run(['xcrun', 'simctl', 'get_app_container', args.udid, 'dev.eidos.interactiontests.xctrunner', 'app'], capture_output=True, text=True, check=True, timeout=15)
            installed = Path(container.stdout.strip())
            hashes = {relative: digest(installed / relative) for relative in manifest['binaries']}
            installed_verification = {'path': str(installed), 'binaries': hashes}
            if hashes != manifest['binaries']: raise RuntimeError('Installed XCTest runner does not match the bound build')
        process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        try:
            status = process.wait(timeout=120 if args.build_only else 180)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGTERM)
            try: process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait()
            status = 124
    finally:
        if args.run_only:
            for bundle in ('dev.eidos.interactionlab', 'dev.eidos.transferlab', 'dev.eidos.interactiontests.xctrunner'):
                result = cleanup_run(['xcrun', 'simctl', 'terminate', args.udid, bundle])
                cleanup.append({'bundle': bundle, 'returncode': result.returncode, 'output': result.stdout + result.stderr})
            for _ in range(2):
                probe = cleanup_run(['xcrun', 'simctl', 'spawn', args.udid, 'launchctl', 'list'])
                owned = [line for line in probe.stdout.splitlines() if any(bundle in line for bundle in ('dev.eidos.interactionlab', 'dev.eidos.transferlab', 'dev.eidos.interactiontests'))]
                observations.append({'time': time.time(), 'owned_services': owned, 'returncode': probe.returncode})
                time.sleep(1)
        if args.build_only and status == 0:
            try:
                manifest = bind_build()
                manifest['build_receipt'] = str(receipt_dir / 'terminal.json')
                manifest_path.write_text(json.dumps(manifest, indent=2))
            except Exception as error:
                provenance_error = str(error)
                status = 1
        if args.run_only:
            log.flush()
            marker = 'EIDOS_XCTEST_BUILD ' + manifest['source_sha256']
            runtime_marker = marker in (receipt_dir / 'output.log').read_text()
            if not runtime_marker and status == 0: status = 1
        cleanup_failed = any(item['returncode'] != 0 or item['owned_services'] for item in observations) or any(item['returncode'] == 124 for item in cleanup)
        if cleanup_failed and status == 0: status = 1
        receipt = {'command': command, 'pid': process.pid if process else None, 'process_group': process.pid if process else None, 'started': started, 'ended': time.time(), 'returncode': status, 'provenance_error': provenance_error, 'runtime_build_marker': runtime_marker, 'build_manifest': manifest, 'installed_runner_verification': installed_verification, 'cleanup': cleanup, 'cleanup_failed': cleanup_failed, 'owned_retirement_observations': observations}
        (receipt_dir / 'terminal.json').write_text(json.dumps(receipt, indent=2))
print(receipt_dir)
raise SystemExit(status)
