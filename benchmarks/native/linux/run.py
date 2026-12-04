#!/usr/bin/env python3
"""Build and run the independent GTK/Cairo baseline on the desktop UI thread."""
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

source = Path(__file__).with_name('baseline.cpp')
flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'gtk4'], text=True))
runtime = f'/run/user/{os.getuid()}'
os.environ.setdefault('XDG_RUNTIME_DIR', runtime)
os.environ.setdefault('WAYLAND_DISPLAY', 'wayland-0')
os.environ.setdefault('DBUS_SESSION_BUS_ADDRESS', f'unix:path={runtime}/bus')
repository=Path(__file__).resolve().parents[3]
revision=subprocess.check_output(['git','-C',str(repository),'rev-parse','HEAD'],text=True).strip()
dirty=bool(subprocess.check_output(['git','-C',str(repository),'status','--porcelain'],text=True).strip())
context=subprocess.run(['systemd-detect-virt'],capture_output=True,text=True).stdout.strip() or 'none'
rust=subprocess.check_output(['rustc','--version'],text=True).strip()
metadata=[f'-DEIDOS_BENCH_RUST={json.dumps(rust)}',f'-DEIDOS_BENCH_CONTEXT="{context}"',f'-DEIDOS_BENCH_REVISION="{revision}"',f'-DEIDOS_BENCH_DIRTY={int(dirty)}']
with tempfile.TemporaryDirectory(prefix='native-baseline-') as directory:
    executable = Path(directory) / 'baseline'
    subprocess.run(['c++', '-O2', '-std=c++17', *metadata, str(source), *flags, '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
