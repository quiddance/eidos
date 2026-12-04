#!/usr/bin/env python3
"""Compile every declarative example and the showcase for one native target."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TARGETS = ('macos', 'ios', 'ipados', 'ios-simulator', 'ipados-simulator', 'linux', 'windows', 'android')

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=TARGETS)
    args = parser.parse_args()
    generation_target = args.target.removesuffix('-simulator')
    examples = sorted((ROOT / 'examples').rglob('*.eidos')) + sorted((ROOT / 'showcase').rglob('*.eidos'))
    if not examples:
        raise SystemExit('No examples found')
    subprocess.run(['cargo', 'build', '--manifest-path', str(ROOT / 'Cargo.toml'), '-p', 'eidos-cli'], check=True)
    for example in examples:
        with tempfile.TemporaryDirectory(prefix='eidos-example-') as directory:
            output = Path(directory) / 'generated'
            subprocess.run(['cargo', 'run', '--manifest-path', str(ROOT / 'Cargo.toml'), '-p', 'eidos-cli', '--', 'build', str(example), '--target', generation_target, '--out', str(output)], check=True)
            subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), args.target, str(output)], check=True)
            artifact = output / 'build' / ({'linux': 'eidos', 'windows': 'Eidos.exe', 'android': 'Eidos.apk'}.get(args.target, 'Eidos.app/Eidos'))
            if not artifact.is_file() or artifact.stat().st_size == 0:
                raise SystemExit(f'Missing native artifact: {artifact}')
            print(f'PASS {args.target}: {example.relative_to(ROOT)}', flush=True)
    print(f'PASS: {len(examples)} native examples for {args.target}')

if __name__ == '__main__':
    main()
