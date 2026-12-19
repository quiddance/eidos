"""Build a temporary Eidos app and run an in-process Swift check."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time
import build

ROOT = build.ROOT


def run_fixture(name: str, rust: str, description: str):
    slug = name.lower()
    bundle_id = f'dev.eidos.{slug}check'
    swift = f'{name}Check.swift'
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument('--udid', help='Booted iPhone or iPad simulator UDID')
    args = parser.parse_args()
    os.environ.setdefault('CARGO_TARGET_DIR', str(ROOT / 'target'))
    build.run('cargo', 'build', '-q', '-p', 'eidos-cli', cwd=ROOT)
    cli = Path(os.environ['CARGO_TARGET_DIR']).resolve() / 'debug/eidos'
    with tempfile.TemporaryDirectory(prefix=f'eidos-{slug}-') as directory:
        app = Path(directory).resolve()
        source = app / 'host'
        (app / 'src').mkdir()
        shutil.copyfile(ROOT / 'Cargo.lock', app / 'Cargo.lock')
        (app / 'Cargo.toml').write_text(f'''[package]
name = "eidos-{slug}-fixture"
version = "0.1.0"
edition = "2021"
[lib]
crate-type = ["staticlib", "rlib"]
[dependencies]
eidos = {{path = "{ROOT}/crates/eidos"}}
[package.metadata.eidos]
identifier = "{bundle_id}"
''')
        (app / 'src/lib.rs').write_text(rust)
        target = 'ios' if args.udid else 'macos'
        build.run(cli, 'build', app, '--target', target, '--out', source)
        shutil.copyfile(ROOT / 'scripts' / swift, source / swift)
        entry = source / 'main.swift'
        code = entry.read_text()
        if args.udid:
            marker = '  final class ViewController: UIViewController {'
            assert code.count(marker) == 1
            code = code.replace(marker, marker + '''
    private var ranCheck = false
    override func viewDidAppear(_ animated: Bool) {
      super.viewDidAppear(animated)
      guard !ranCheck else { return }
      ranCheck = true
      Task { @MainActor in await checkAppleFixture(self.host) }
    }
''')
        else:
            code, count = re.subn(r'  let application = NSApplication.shared.*?  application.run\(\)', '''
  let application = NSApplication.shared
  application.setActivationPolicy(.prohibited)
  let host = EidosHost()
  let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 360, height: 600),
                        styleMask: [.titled], backing: .buffered, defer: false)
  window.contentView = host.root
  host.resize(CGSize(width: 360, height: 600))
  Task { @MainActor in await checkAppleFixture(host) }
  application.run()
''', code, flags=re.DOTALL)
            assert count == 1
        entry.write_text(code.replace('checkAppleFixture(', f'check{name}('))
        build.apple(source, 'ios-simulator' if args.udid else 'macos')
        bundle = source / 'build/Eidos.app'
        if args.udid:
            build.run('xcrun', 'simctl', 'install', args.udid, bundle)
            command = ['xcrun', 'simctl', 'launch', args.udid, bundle_id]
        else:
            command = [bundle / 'Contents/MacOS/Eidos']
        try:
            if args.udid:
                data = Path(build.capture('xcrun', 'simctl', 'get_app_container', args.udid, bundle_id, 'data')) / 'Documents'
                result = data / 'result'
                result.unlink(missing_ok=True)
                build.run(*command)
                for _ in range(120):
                    value = result.read_text() if result.exists() else 'Waiting for app'
                    if value.startswith(('PASS', 'FAIL')):
                        break
                    time.sleep(0.15)
                print(value)
                if not value.startswith('PASS'):
                    raise SystemExit(f'Native {slug} check failed')
                return
            result = subprocess.run(command, capture_output=True, text=True, timeout=45)
            print(result.stdout + result.stderr)
            if result.returncode or f'PASS: native {slug}' not in result.stdout + result.stderr:
                raise SystemExit(f'Native {slug} check failed')
        finally:
            if args.udid:
                build.run('xcrun', 'simctl', 'uninstall', args.udid, bundle_id)
