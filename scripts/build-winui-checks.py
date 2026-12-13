#!/usr/bin/env python3
"""Cross-build the WinUI embedding and UI Automation checks for ARM64."""
import argparse
from pathlib import Path
import subprocess
import sys

from winui import Arm64

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New output directory')
    output = parser.parse_args().output.resolve()
    sdk = Arm64()
    output.mkdir(parents=True)
    for name, fixture in [('embedded', 'EmbeddedCheck'), ('task-manager', 'TasksCheck')]:
        source = output / name
        subprocess.run(['cargo', 'run', '-q', '-p', 'eidos-cli', '--', 'build',
                        'examples/rust-' + name, '--target', 'windows', '--out', source],
                       cwd=ROOT, check=True)
        subprocess.run([sys.executable, ROOT / 'scripts/build.py', 'windows', source], check=True)
        folder = source / 'build'
        embedded = name == 'embedded'
        consumer = 'check-windows-embedded.cpp' if embedded else 'check-windows-tasks.cpp'
        obj = folder / (fixture + '.obj')
        sdk.compile(ROOT / 'scripts' / consumer, obj, [source])
        inputs = [obj, folder / 'EidosHost.lib'] if embedded else [obj]
        sdk.link(folder / (fixture + '.exe'), inputs, console=True)
        print(folder / (fixture + '.exe'))


if __name__ == '__main__':
    main()
