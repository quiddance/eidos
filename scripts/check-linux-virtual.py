#!/usr/bin/env python3
"""Compile and run the GTK variable-list conformance check for a generated records app."""
import argparse
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('source', type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
source = args.source.resolve()
config = json.loads((source / 'eidos-build.json').read_text(encoding='utf-8'))
triple = subprocess.check_output(['rustc', '-vV'], text=True).split('host: ')[1].splitlines()[0]
target = Path(os.environ.get('CARGO_TARGET_DIR', root / 'target'))
library = target / triple / 'release' / ('lib' + config['cargo_library'] + '.a')
flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'gtk4'], text=True))
runtime = f'/run/user/{os.getuid()}'
os.environ.setdefault('XDG_RUNTIME_DIR', runtime)
os.environ.setdefault('WAYLAND_DISPLAY', 'wayland-0')
os.environ.setdefault('DBUS_SESSION_BUS_ADDRESS', f'unix:path={runtime}/bus')
with tempfile.TemporaryDirectory(prefix='eidos-virtual-') as directory:
    executable = Path(directory) / 'check'
    subprocess.run(['cc', '-O2', '-std=c11', '-Wno-deprecated-declarations', f'-DEIDOS_LINUX_MAIN="{source / "main.c"}"', '-I', str(source), '-I', str(root / 'include'), str(root / 'scripts/check-linux-virtual-native.c'), str(library), *flags, '-ldl', '-lpthread', '-lm', '-o', str(executable)], check=True)
    result = subprocess.run([str(executable)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    assert not result.stderr, result.stderr
    print(result.stdout, end='')
