#!/usr/bin/env python3
"""Cross-build the Chromium GTK host module on macOS with a Linux sysroot."""
import argparse
import os
import json
import shutil
from pathlib import Path
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[3]


def build(args):
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    sysroot = args.sysroot.resolve(strict=True)
    clang = args.clang.resolve(strict=True)
    linker = clang.parent / 'ld.lld'
    if not linker.is_file():
        raise SystemExit('ld.lld must be beside clang')
    env = dict(os.environ, CARGO_NET_OFFLINE='true')
    env['PKG_CONFIG_SYSROOT_DIR'] = str(sysroot)
    env['PKG_CONFIG_LIBDIR'] = os.pathsep.join(str(sysroot / directory) for directory in (
        'usr/lib/aarch64-linux-gnu/pkgconfig', 'usr/lib/pkgconfig', 'usr/share/pkgconfig'))
    env['PKG_CONFIG_PATH'] = ''
    flags = shlex.split(subprocess.check_output(
        ['pkg-config', '--cflags', '--libs', 'gtk4'], env=env, text=True))
    base = [str(clang), '--target=aarch64-linux-gnu', '--sysroot=' + str(sysroot),
            '--gcc-toolchain=' + str(sysroot / 'usr'), '-fuse-ld=' + str(linker)]
    wrapper = out / 'linux-linker'
    wrapper.write_text('#!/bin/sh\nexec ' + shlex.join(base) + ' "$@"\n')
    wrapper.chmod(0o755)
    env['CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER'] = str(wrapper)
    env['CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_RUSTFLAGS'] = '-C relocation-model=pic'
    generated = out / 'generated'
    if generated.exists():
        metadata = generated / 'eidos-build.json'
        if not metadata.is_file() or json.loads(metadata.read_text()).get('cargo_package') != 'eidos-browser':
            raise SystemExit('Refusing to replace an unrecognized generated directory')
        shutil.rmtree(generated)

    def run(*command):
        subprocess.run([str(value) for value in command], cwd=ROOT, env=env, check=True)

    run('cargo', 'run', '--offline', '-q', '-p', 'eidos-cli', '--', 'build',
        ROOT / 'examples/rust-browser', '--target', 'linux', '--out', generated)
    run('cargo', 'build', '--offline', '-p', 'eidos-browser', '--lib', '--release',
        '--target', 'aarch64-unknown-linux-gnu', '--target-dir', out / 'cargo')
    objects = []
    for source in [generated / 'main.c', Path(__file__).with_name('gtk_host.c')]:
        obj = out / (source.stem + '.o')
        run(*base[:-1], '-O2', '-fPIC', '-Wall', '-Wextra',
            *(['-Werror'] if source.name == 'gtk_host.c' else []),
            '-DEIDOS_EXTERNAL_HOST', '-I', generated, '-I', ROOT / 'include',
            *[flag for flag in flags if not flag.startswith(('-l', '-L', '-Wl,'))],
            '-c', source, '-o', obj)
        objects.append(obj)
    library = out / 'cargo/aarch64-unknown-linux-gnu/release/libeidos_browser.a'
    run(*base, '-shared', '-Wl,-z,defs', *objects, library, *flags,
        '-ldl', '-lpthread', '-lm', '-o', out / 'libEidosChromiumUI.so')
    print(out / 'libEidosChromiumUI.so')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--clang', type=Path, required=True)
    parser.add_argument('--sysroot', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    build(parser.parse_args())
