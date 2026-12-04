#!/usr/bin/env python3
"""Run native UIKit actions/getters in an app-scoped simulator fixture."""
from pathlib import Path
import json
import shutil
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[1]
source=Path(sys.argv[1]).resolve()
udid=sys.argv[2]
config=json.loads((source/'eidos-build.json').read_text(encoding='utf-8'))
original=source/'build/Eidos.app'
if not original.is_dir(): raise SystemExit('Build the normal app before running the simulator fixture')
with tempfile.TemporaryDirectory(prefix='eidos-uikit-check-') as directory:
    output=Path(directory)/'app'
    shutil.copytree(source,output,ignore=shutil.ignore_patterns('build'))
    for backend in (ROOT/'backends/apple').glob('*.swift'):
        if backend.name != 'ApplicationNative.swift': shutil.copy2(backend, output/backend.name)
    text=(output/'main.swift').read_text(encoding='utf-8')
    marker='  final class ViewController: UIViewController {'
    if marker not in text: raise SystemExit('UIKit view controller not found')
    check=(ROOT/'scripts/UIKitCheck.swift').read_text(encoding='utf-8')
    text=text.replace(marker,check+'\n'+marker+'\n    override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); DispatchQueue.main.async { nativeCheck(self) } }')
    (output/'main.swift').write_text(text,encoding='utf-8')
    subprocess.run([sys.executable,str(ROOT/'scripts/build.py'),'ios-simulator',str(output)],check=True)
    subprocess.run(['xcrun','simctl','terminate',udid,config['identifier']],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    subprocess.run(['xcrun','simctl','install',udid,str(output/'build/Eidos.app')],check=True)
    try:
        result=subprocess.run(['xcrun','simctl','launch','--console',udid,config['identifier']],text=True,encoding='utf-8',stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=90)
        print(result.stdout)
        if result.returncode != 0 or 'PASS: UIKit' not in result.stdout: raise SystemExit(1)
    finally:
        subprocess.run(['xcrun','simctl','terminate',udid,config['identifier']],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        subprocess.run(['xcrun','simctl','install',udid,str(original)],check=True)
