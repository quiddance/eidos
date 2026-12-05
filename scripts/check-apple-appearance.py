#!/usr/bin/env python3
"""Exercise appearance getters/actions in the actual AppKit adapter."""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix='eidos-native-appearance-') as directory:
    target = Path(directory) / 'app'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('build'))
    main = target / 'main.swift'
    text = main.read_text(encoding='utf-8')
    replacement = (ROOT / 'scripts/AppearanceCheck.swift').read_text(encoding='utf-8')
    text, count = re.subn(r'  let application = NSApplication.shared.*?  application.run\(\)', lambda _: replacement, text, flags=re.DOTALL)
    if count != 1: raise SystemExit('AppKit entry point not found')
    main.write_text(text, encoding='utf-8')
    subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'macos', str(target)], check=True)
    subprocess.run([str(target / 'build/Eidos.app/Contents/MacOS/Eidos')], check=True)
