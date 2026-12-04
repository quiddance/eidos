#!/usr/bin/env python3
"""Build an external GTK host and exercise two instances in a caller-owned window."""
import json, os, shlex, shutil, subprocess, sys, tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
source=Path(sys.argv[1]).resolve()
runtime=f'/run/user/{os.getuid()}'
os.environ.setdefault('XDG_RUNTIME_DIR',runtime)
os.environ.setdefault('WAYLAND_DISPLAY','wayland-0')
os.environ.setdefault('DBUS_SESSION_BUS_ADDRESS',f'unix:path={runtime}/bus')
with tempfile.TemporaryDirectory(prefix='eidos-gtk-external-') as directory:
    target=Path(directory)/'host'
    shutil.copytree(source,target,ignore=shutil.ignore_patterns('build'))
    for file in (ROOT/'backends/linux').iterdir():
        if file.is_file() and file.name!='ApplicationNative.h':shutil.copy2(file,target/file.name)
    config=json.loads((target/'eidos-build.json').read_text())
    config.setdefault('native',{})['entry']='external'
    (target/'eidos-build.json').write_text(json.dumps(config))
    subprocess.run([sys.executable,str(ROOT/'scripts/build.py'),'linux',str(target)],check=True)
    flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','gtk4'],text=True))
    executable=Path(directory)/'consumer'
    subprocess.run(['cc','-O2','-I',str(target),'-I',str(ROOT/'include'),str(ROOT/'scripts/check-linux-embedded.c'),'-L',str(target/'build'),'-lEidosHost','-Wl,-rpath,'+str(target/'build'),*flags,'-o',str(executable)],check=True)
    result=subprocess.run([str(executable)],text=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=30)
    print(result.stdout,end='')
    if result.returncode or result.stderr:raise SystemExit(result.stderr or f'Consumer exited {result.returncode}')
    assert 'PASS: GTK external' in result.stdout
