#!/usr/bin/env python3
"""Check layout through an application-owned AppKit or UIKit host."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('source', type=Path)
parser.add_argument('--udid')
args = parser.parse_args()
source = args.source.resolve()
config = json.loads((source / 'eidos-build.json').read_text())
normal = source / 'build/Eidos.app'
if not normal.is_dir():
    raise SystemExit('Build the normal application before checking it')
with tempfile.TemporaryDirectory(prefix='eidos-layout-check-') as directory:
    target = Path(directory) / 'app'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
    shutil.copy2(ROOT / 'scripts/LayoutCheck.swift', target / 'LayoutCheck.swift')
    main = target / 'main.swift'
    text = main.read_text()
    if args.udid:
        marker = '  final class ViewController: UIViewController {'
        if marker not in text:
            raise SystemExit('Missing UIKit entry point')
        text = text.replace(marker, marker + '\n override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); DispatchQueue.main.async { layoutCheck(self.host) } }')
    else:
        text, count = re.subn(r'  let application = NSApplication.shared.*?  application.run\(\)',
            lambda _: '  let application = NSApplication.shared\n  let host = EidosHost()\n  DispatchQueue.main.async { layoutCheck(host) }\n  application.run()', text, flags=re.DOTALL)
        if count != 1:
            raise SystemExit('Missing AppKit entry point')
    main.write_text(text)
    build = subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'ios-simulator' if args.udid else 'macos', str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (source / 'build/layout-check-build.log').write_text(build.stdout)
    print(build.stdout)
    if build.returncode:
        raise SystemExit(build.returncode)
    if args.udid:
        subprocess.run(['xcrun', 'simctl', 'terminate', args.udid, config['identifier']], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(['xcrun', 'simctl', 'install', args.udid, str(target / 'build/Eidos.app')], check=True)
        command = ['xcrun', 'simctl', 'launch', '--console', args.udid, config['identifier']]
    else:
        command = [str(target / 'build/Eidos.app/Contents/MacOS/Eidos')]
    try:
        result = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        (source / 'build/layout-check-runtime.log').write_text(result.stdout)
        (source / 'build/layout-check-terminal.json').write_text(json.dumps({'returncode': result.returncode, 'udid': args.udid}))
        print(result.stdout)
        if result.returncode or 'PASS: Eidos layout' not in result.stdout:
            raise SystemExit(1)
    finally:
        if args.udid:
            subprocess.run(['xcrun', 'simctl', 'terminate', args.udid, config['identifier']], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            subprocess.run(['xcrun', 'simctl', 'install', args.udid, str(normal)], check=True)
