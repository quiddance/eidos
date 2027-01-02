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


def build_cli():
    result = subprocess.run(
        ['cargo', 'build', '--locked', '--message-format=json', '--manifest-path',
         str(ROOT / 'Cargo.toml'), '-p', 'eidos-cli', '--bin', 'eidos'],
        stdout=subprocess.PIPE, encoding='utf-8',
    )
    binaries = []
    for line in result.stdout.splitlines():
        message = json.loads(line)
        if message['reason'] == 'compiler-message':
            diagnostic = message['message']
            print(diagnostic.get('rendered') or diagnostic['message'], file=sys.stderr)
        elif (message['reason'] == 'compiler-artifact' and message['target']['name'] == 'eidos'
              and 'bin' in message['target']['kind'] and message.get('executable')):
            binaries.append(Path(message['executable']))
    result.check_returncode()
    if len(binaries) != 1 or not binaries[0].is_file():
        raise SystemExit(f'Expected one built eidos executable, Cargo reported {binaries}')
    return binaries[0]


def select_examples(examples, shard, shards):
    if not 1 <= shard <= shards <= len(examples):
        raise ValueError(f'Expected 1 <= shard <= shards <= {len(examples)} (example count)')
    return examples[shard - 1::shards]


def self_check():
    for size in (1, 2, 7, 34, 35):
        examples = list(range(size))
        for count in range(1, size + 1):
            parts = [select_examples(examples, index, count) for index in range(1, count + 1)]
            assert all(parts)
            assert sorted(item for part in parts for item in part) == examples
            assert all(item % count == index for index, part in enumerate(parts) for item in part)
    for shard, shards in ((0, 1), (1, 0), (2, 1), (1, 35)):
        try:
            select_examples(range(34), shard, shards)
        except ValueError:
            continue
        raise AssertionError(f'Accepted invalid shard {shard}/{shards}')
    print('PASS: round-robin example partitions')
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


def check_examples(examples, target, cli, objects):
    generation_target = target.removesuffix('-simulator')
    for index, example in enumerate(examples):
        with tempfile.TemporaryDirectory(prefix='eidos-example-') as directory:
            output = Path(directory) / 'generated'
            subprocess.run([cli, 'build', str(example), '--target', generation_target, '--out', str(output)], check=True)
            command = [sys.executable, str(ROOT / 'scripts/build.py'), target, str(output)]
            if index > 0 and target in ('macos', 'ios-simulator', 'ipados-simulator'):
                command.extend(['--check-objects', objects])
            subprocess.run(command, check=True)
            for artifact in artifacts(output, target):
                if not artifact.is_file() or artifact.stat().st_size == 0:
                    raise SystemExit(f'Missing native artifact: {artifact}')
            print(f'PASS {target}: {example.relative_to(ROOT)}', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=TARGETS, nargs='?')
    parser.add_argument('--self-check', action='store_true')
    parser.add_argument('--shard', type=int, default=1, help='1-based shard number')
    parser.add_argument('--shards', type=int, default=1, help='total number of shards')
    args = parser.parse_args()
    if args.self_check:
        self_check()
        return
    if not args.target:
        parser.error('target is required unless --self-check is used')
    examples = sorted((ROOT / 'examples').rglob('Cargo.toml'))
    if not examples:
        raise SystemExit('No examples found')
    try:
        examples = select_examples(examples, args.shard, args.shards)
    except ValueError as error:
        parser.error(str(error))
    print(f'{args.target} shard {args.shard}/{args.shards}: {len(examples)} examples', flush=True)
    cli = build_cli()
    with tempfile.TemporaryDirectory(prefix='eidos-check-') as directory:
        check_examples(examples, args.target, cli, directory)
    print(f'PASS: {len(examples)} native examples for {args.target}')

if __name__ == '__main__':
    main()
