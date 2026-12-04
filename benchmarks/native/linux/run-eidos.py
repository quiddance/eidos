#!/usr/bin/env python3
"""Run native GTK benchmarks against a generated native-bench application."""
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
def verify_generated(root: Path, source: Path) -> None:
    backend = root / 'backends/linux'
    files = [(path, path.relative_to(backend))
             for path in sorted(backend.rglob('*')) if path.is_file()]
    files.append((root / 'include/eidos_ui.h', Path('eidos_ui.h')))
    for current, relative in files:
        generated = source / relative
        if not generated.is_file() or generated.read_bytes() != current.read_bytes():
            raise SystemExit(
                f'Generated Linux source is missing or stale: {generated}. '
                'Regenerate this project with the current repository eidos CLI '
                '(cargo run -p eidos-cli -- build <app> --target linux --out <directory>) '
                'before running the benchmark.')


def main() -> None:
    root=Path(__file__).resolve().parents[3]
    source=Path(sys.argv[1]).resolve()
    verify_generated(root, source)
    config=json.loads((source/'eidos-build.json').read_text(encoding='utf-8'))
    triple=subprocess.check_output(['rustc','-vV'],text=True).split('host: ')[1].splitlines()[0]
    library=Path(os.environ.get('CARGO_TARGET_DIR',root/'target'))/triple/'release'/('lib'+config['cargo_library']+'.a')
    flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','gtk4'],text=True))
    runtime=f'/run/user/{os.getuid()}'
    os.environ.setdefault('XDG_RUNTIME_DIR',runtime);os.environ.setdefault('WAYLAND_DISPLAY','wayland-0');os.environ.setdefault('DBUS_SESSION_BUS_ADDRESS',f'unix:path={runtime}/bus')
    repository=Path(__file__).resolve().parents[3]
    revision=subprocess.check_output(['git','-C',str(repository),'rev-parse','HEAD'],text=True).strip()
    dirty=bool(subprocess.check_output(['git','-C',str(repository),'status','--porcelain'],text=True).strip())
    context=subprocess.run(['systemd-detect-virt'],capture_output=True,text=True).stdout.strip() or 'none'
    rust=subprocess.check_output(['rustc','--version'],text=True).strip()
    metadata=[f'-DEIDOS_BENCH_RUST={json.dumps(rust)}',f'-DEIDOS_BENCH_CONTEXT="{context}"',f'-DEIDOS_BENCH_REVISION="{revision}"',f'-DEIDOS_BENCH_DIRTY={int(dirty)}']
    with tempfile.TemporaryDirectory(prefix='eidos-bench-') as directory:
     executable=Path(directory)/'benchmark'
     subprocess.run(['cc','-O2','-std=c11','-D_POSIX_C_SOURCE=200809L',*metadata,'-Wno-deprecated-declarations',f'-DEIDOS_LINUX_MAIN="{source / "main.c"}"','-I'+str(source),'-I'+str(root/'include'),str(Path(__file__).with_name('eidos.c')),str(library),*flags,'-ldl','-lpthread','-lm','-o',str(executable)],check=True)
     subprocess.run([str(executable)],check=True)


if __name__ == '__main__':
    main()
