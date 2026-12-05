#!/usr/bin/env python3
"""Exercise system services through a generated Rust application."""
import argparse, json, re, shutil, subprocess, sys, tempfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser()
p.add_argument('source', type=Path)
p.add_argument('--udid')
a = p.parse_args()
source = a.source.resolve()
config = json.loads((source/'eidos-build.json').read_text())
normal = source/'build/Eidos.app'
if not normal.exists(): raise SystemExit('Build the normal application first')
with tempfile.TemporaryDirectory(prefix='eidos-system-services-') as directory:
    target = Path(directory)/'app'
    shutil.copytree(source,target,ignore=shutil.ignore_patterns('build'))
    for file in (ROOT/'backends/apple').glob('*.swift'):
        if file.name != 'ApplicationNative.swift': shutil.copy2(file,target/file.name)
    shutil.copy2(ROOT/'scripts/SystemServicesCheck.swift',target/'SystemServicesCheck.swift')
    main=target/'main.swift'
    text=main.read_text()
    if a.udid:
        marker='  final class ViewController: UIViewController {'
        text=text.replace(marker,marker+'\n override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); Task { @MainActor in await systemServicesIntegrationCheck(self.host) } }')
    else:
        text, count = re.subn(
            r'  let application = NSApplication.shared.*?  application.run\(\)',
            lambda _: '  let application = NSApplication.shared\n  let host = EidosHost()\n  Task { @MainActor in await systemServicesIntegrationCheck(host) }\n  application.run()',
            text, flags=re.DOTALL)
        if count != 1: raise SystemExit('Missing AppKit entry point')
    main.write_text(text)
    build = subprocess.run([sys.executable,str(ROOT/'scripts/build.py'),'ios-simulator' if a.udid else 'macos',str(target)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (source/'build/service-check-build.log').write_text(build.stdout)
    print(build.stdout)
    if build.returncode: raise SystemExit(build.returncode)
    if a.udid:
        subprocess.run(['xcrun','simctl','terminate',a.udid,config['identifier']],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        subprocess.run(['xcrun','simctl','install',a.udid,str(target/'build/Eidos.app')],check=True)
        command=['xcrun','simctl','launch','--console',a.udid,config['identifier']]
    else: command=[str(target/'build/Eidos.app/Contents/MacOS/Eidos')]
    try:
        result=subprocess.run(command,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=90)
        (source/'build/service-check-runtime.log').write_text(result.stdout)
        (source/'build/service-check-terminal.json').write_text(json.dumps({'returncode': result.returncode, 'udid': a.udid}))
        print(result.stdout)
        if result.returncode or 'PASS: Eidos system services integration' not in result.stdout: raise SystemExit(1)
    finally:
        if a.udid:
            subprocess.run(['xcrun','simctl','terminate',a.udid,config['identifier']],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            subprocess.run(['xcrun','simctl','install',a.udid,str(normal)],check=True)
