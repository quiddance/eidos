#!/usr/bin/env python3
"""Exercise native extension and worker delivery in an application-scoped host."""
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
with tempfile.TemporaryDirectory(prefix='eidos-native-integration-') as directory:
    target = Path(directory)/'app'
    shutil.copytree(source,target,ignore=shutil.ignore_patterns('build'))
    for file in (ROOT/'backends/apple').glob('*.swift'):
        if file.name != 'ApplicationNative.swift': shutil.copy2(file,target/file.name)
    shutil.copy2(ROOT/'scripts/NativeIntegrationCheck.swift',target/'NativeIntegrationCheck.swift')
    main=target/'main.swift'
    text=main.read_text()
    if a.udid:
        marker='  final class ViewController: UIViewController {'
        text=text.replace(marker,marker+'\n override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); Task { @MainActor in await integrationCheck(self.host) } }')
    else:
        marker='      NSApp.activate(ignoringOtherApps: true)'
        text=text.replace(marker,marker+'\n Task { @MainActor in await integrationCheck(self.host) }')
    main.write_text(text)
    subprocess.run([sys.executable,str(ROOT/'scripts/build.py'),'ios-simulator' if a.udid else 'macos',str(target)],check=True)
    if a.udid:
        subprocess.run(['xcrun','simctl','terminate',a.udid,config['identifier']],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        subprocess.run(['xcrun','simctl','install',a.udid,str(target/'build/Eidos.app')],check=True)
        command=['xcrun','simctl','launch','--console',a.udid,config['identifier']]
    else: command=[str(target/'build/Eidos.app/Contents/MacOS/Eidos')]
    try:
        result=subprocess.run(command,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=90)
        print(result.stdout)
        if result.returncode or 'PASS: native integration' not in result.stdout: raise SystemExit(1)
    finally:
        if a.udid:
            subprocess.run(['xcrun','simctl','terminate',a.udid,config['identifier']],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            subprocess.run(['xcrun','simctl','install',a.udid,str(normal)],check=True)
