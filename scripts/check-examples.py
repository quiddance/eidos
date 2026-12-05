#!/usr/bin/env python3
"""Compile every Rust application example for one native target."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TARGETS = ('macos', 'ios', 'ipados', 'ios-simulator', 'ipados-simulator', 'linux', 'windows', 'android')

def artifacts(output, target):
    external = json.loads((output / 'eidos-build.json').read_text()).get('native', {}).get('entry') == 'external'
    if external:
        names = {
            'linux': ('libEidosHost.so',),
            'windows': ('EidosHost.dll', 'EidosHost.lib'),
            'android': ('EidosHost-sources.zip', 'classes.jar', 'lib/arm64-v8a/libeidos_app.so'),
        }.get(target, ('libEidosHost.a', 'EidosHost.swiftmodule'))
    else:
        names = ({'macos': 'Eidos.app/Contents/MacOS/Eidos', 'linux': 'eidos', 'windows': 'Eidos.exe', 'android': 'Eidos.apk'}.get(target, 'Eidos.app/Eidos'),)
    return [output / 'build' / name for name in names]


def self_check():
    with tempfile.TemporaryDirectory(prefix='eidos-artifacts-') as directory:
        output = Path(directory)
        for external in (False, True):
            (output / 'eidos-build.json').write_text(json.dumps({'native': {'entry': 'external' if external else 'application'}}))
            for target in TARGETS:
                selected = [path.relative_to(output / 'build').as_posix() for path in artifacts(output, target)]
                if external:
                    assert not any(name.endswith(('.exe', '.apk', 'app/Eidos')) for name in selected)
                    assert len(selected) == (3 if target == 'android' else 1 if target == 'linux' else 2)
                else:
                    assert len(selected) == 1
                    assert selected[0] == {'macos': 'Eidos.app/Contents/MacOS/Eidos', 'linux': 'eidos', 'windows': 'Eidos.exe', 'android': 'Eidos.apk'}.get(target, 'Eidos.app/Eidos')
        assert artifacts(output, 'ios-simulator')[1].name == 'EidosHost.swiftmodule'
    print('PASS: standalone and external artifact selection across all targets')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=TARGETS, nargs='?')
    parser.add_argument('--self-check', action='store_true')
    args = parser.parse_args()
    if args.self_check:
        self_check()
        return
    if not args.target:
        parser.error('target is required unless --self-check is used')
    generation_target = args.target.removesuffix('-simulator')
    examples = sorted((ROOT / 'examples').rglob('Cargo.toml'))
    if not examples:
        raise SystemExit('No examples found')
    subprocess.run(['cargo', 'build', '--manifest-path', str(ROOT / 'Cargo.toml'), '-p', 'eidos-cli'], check=True)
    for example in examples:
        with tempfile.TemporaryDirectory(prefix='eidos-example-') as directory:
            output = Path(directory) / 'generated'
            subprocess.run(['cargo', 'run', '--manifest-path', str(ROOT / 'Cargo.toml'), '-p', 'eidos-cli', '--', 'build', str(example), '--target', generation_target, '--out', str(output)], check=True)
            subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), args.target, str(output)], check=True)
            for artifact in artifacts(output, args.target):
                if not artifact.is_file() or artifact.stat().st_size == 0:
                    raise SystemExit(f'Missing native artifact: {artifact}')
            print(f'PASS {args.target}: {example.relative_to(ROOT)}', flush=True)
    print(f'PASS: {len(examples)} native examples for {args.target}')

if __name__ == '__main__':
    main()
