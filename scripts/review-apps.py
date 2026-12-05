#!/usr/bin/env python3
"""Build the interactive example set and optionally install it on a simulator."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
APPS = ('virtual-records', 'drawing-studio', 'state-lab', 'task-manager', 'form', 'dashboard', 'appearance', 'native-studio', 'async-catalog', 'system-services', 'layout-lab', 'file-workbench', 'controls-lab', 'editor-lab', 'picker-lab', 'split-lab', 'image-gallery', 'environment-lab', 'focus-lab', 'keyboard-lab', 'dialog-lab', 'menu-lab', 'window-lab', 'interaction-lab', 'transfer-lab')
TARGETS = ('macos', 'ios-simulator', 'ipados-simulator', 'android', 'linux', 'windows')


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=TARGETS)
    parser.add_argument('--app', action='append', choices=APPS, help='Build only this app; repeat to select several')
    parser.add_argument('--device', help='Install on this simulator UDID or Android serial')
    args = parser.parse_args()
    if args.device and args.target not in ('ios-simulator', 'ipados-simulator', 'android'):
        parser.error('--device requires an Apple simulator or Android target')
    destination = ROOT / 'build' / 'review-apps' / args.target
    destination.mkdir(parents=True, exist_ok=True)
    catalog_path = destination / 'catalog.json'
    catalog = json.loads(catalog_path.read_text()) if catalog_path.exists() else []
    for app in args.app or APPS:
        # A fresh generation directory prevents old native templates entering a build.
        with tempfile.TemporaryDirectory(prefix=f'{app}-', dir=destination) as temporary:
            source = Path(temporary) / 'generated'
            run('cargo', 'run', '--quiet', '-p', 'eidos-cli', '--', 'build',
                ROOT / 'examples' / f'rust-{app}' / 'Cargo.toml',
                '--target', args.target.removesuffix('-simulator'), '--out', source)
            run(sys.executable, ROOT / 'scripts' / 'build.py', args.target, source)
            metadata = json.loads((source / 'eidos-build.json').read_text(encoding='utf-8'))
            title, identifier = metadata['title'], metadata['identifier']
            if args.target in ('macos', 'ios-simulator', 'ipados-simulator'):
                artifact = destination / f'{title}.app'
                if artifact.exists():
                    shutil.rmtree(artifact)
                shutil.copytree(source / 'build' / 'Eidos.app', artifact)
                if args.device:
                    run('xcrun', 'simctl', 'install', args.device, artifact)
                    launch = ['xcrun', 'simctl', 'launch', args.device, identifier]
                else:
                    launch = ['open', str(artifact)] if args.target == 'macos' else []
            else:
                extension = '.apk' if args.target == 'android' else '.exe' if args.target == 'windows' else ''
                original = 'Eidos.apk' if args.target == 'android' else 'Eidos.exe' if args.target == 'windows' else 'eidos'
                artifact = destination / f'{title}{extension}'
                shutil.copy2(source / 'build' / original, artifact)
                launch = [str(artifact)]
                if args.target == 'android':
                    launch = []
                    if args.device:
                        run('adb', '-s', args.device, 'install', '-r', artifact)
                        launch = ['adb', '-s', args.device, 'shell', 'am', 'start', '-n', f'{identifier}/dev.eidos.EidosHost']
            catalog = [entry for entry in catalog if entry.get('app') != app]
            catalog.append(dict(app=app, title=title, identifier=identifier, artifact=str(artifact), launch=launch))
            print(f'Ready: {artifact}', flush=True)
    (destination / 'catalog.json').write_text(json.dumps(catalog, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
