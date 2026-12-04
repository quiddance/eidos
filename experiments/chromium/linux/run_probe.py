#!/usr/bin/env python3
"""Compile and exercise GTK4/Wayland surface access and GLib dispatch; does not embed Chromium."""
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

source = Path(__file__).with_name('gtk_wayland_probe.c')
flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'gtk4'], text=True))
os.environ.setdefault('XDG_RUNTIME_DIR', f'/run/user/{os.getuid()}')
os.environ.setdefault('WAYLAND_DISPLAY', 'wayland-0')
os.environ.setdefault('DBUS_SESSION_BUS_ADDRESS', f'unix:path=/run/user/{os.getuid()}/bus')
with tempfile.TemporaryDirectory(prefix='eidos-gtk-probe-') as directory:
    binary = Path(directory) / 'probe'
    subprocess.run(['cc', '-O2', str(source), *flags, '-o', str(binary)], check=True)
    process = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10, check=True)
    result = json.loads(process.stdout)
    assert result['wayland'] and result['native_surface'] and result['native_display']
    assert result['glib_timer_dispatches'] == 5 and result['native_actions'] == 1
    assert not process.stderr, process.stderr
    print(json.dumps(result, indent=2))
