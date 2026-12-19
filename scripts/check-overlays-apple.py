#!/usr/bin/env python3
"""Check overlay dismissal, modality and toast expiry with native AppKit or a booted UIKit simulator."""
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
BUNDLE = "dev.eidos.overlayscheck"
SOURCE = r'''
use eidos::*;
fn app() -> Ui {
    let mut ui = Ui::new("Overlays", "dev.eidos.overlayscheck", 360., 600.);
    let open = signal(false);
    let show = open.clone();
    let anchor = ui.button("Open", move || show.set(true));
    let close = open.clone();
    ui.dialog(Overlay::new("Settings").opener(&anchor), open, move |ui| {
        let close = close.clone();
        ui.button("Done", move || close.set(false));
    });
    let open = signal(false);
    let show = open.clone();
    let pop = ui.button("Preview", move || show.set(true));
    ui.popover(&pop, "Preview", open, |ui| { ui.text(|| "Preview content".into()); });
    let open = signal(false);
    let show = open.clone();
    let sheet = ui.button("Edit", move || show.set(true));
    ui.sheet(Overlay::new("Edit").opener(&sheet), open, |ui| {
        ui.input("Name", signal("Anna".to_owned()));
    });
    let visible = signal(false);
    let show = visible.clone();
    ui.button("Save", move || show.set(true));
    ui.toast(Toast::new("Saved").duration(std::time::Duration::from_millis(500)), visible);
    let actions = || vec![MenuItem::Action { key: 1, label: "Print".into(), enabled: true, checked: None }];
    ui.context_menu(&anchor, actions, |_| {});
    ui.dropdown("Actions", actions, |_| {});
    ui
}
eidos::app!(app);
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--udid', help='Booted iPhone or iPad simulator UDID')
    args = parser.parse_args()
    os.environ.setdefault('CARGO_TARGET_DIR', str(ROOT / 'target'))
    build.run('cargo', 'build', '-q', '-p', 'eidos-cli', cwd=ROOT)
    cli = Path(os.environ['CARGO_TARGET_DIR']).resolve() / 'debug/eidos'
    with tempfile.TemporaryDirectory(prefix='eidos-overlays-') as directory:
        app = Path(directory).resolve()
        source = app / 'host'
        (app / 'src').mkdir()
        shutil.copyfile(ROOT / 'Cargo.lock', app / 'Cargo.lock')
        (app / 'Cargo.toml').write_text(f'''[package]
name = "eidos-overlays-fixture"
version = "0.1.0"
edition = "2021"
[lib]
crate-type = ["staticlib", "rlib"]
[dependencies]
eidos = {{path = "{ROOT}/crates/eidos"}}
[package.metadata.eidos]
identifier = "{BUNDLE}"
''')
        (app / 'src/lib.rs').write_text(SOURCE)
        target = 'ios' if args.udid else 'macos'
        build.run(cli, 'build', app, '--target', target, '--out', source)
        shutil.copyfile(ROOT / 'scripts/OverlaysCheck.swift', source / 'OverlaysCheck.swift')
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
      Task { @MainActor in await checkOverlays(self.host) }
    }
''')
        else:
            code, count = re.subn(r'  let application = NSApplication.shared.*?  application.run\(\)', '''
  let application = NSApplication.shared
  application.setActivationPolicy(.accessory)
  let host = EidosHost()
  let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 360, height: 600),
                        styleMask: [.titled], backing: .buffered, defer: false)
  window.contentView = host.root
  host.managesWindows = true
  window.makeKeyAndOrderFront(nil)
  host.resize(CGSize(width: 360, height: 600))
  Task { @MainActor in await checkOverlays(host) }
  application.run()
''', code, flags=re.DOTALL)
            assert count == 1
        entry.write_text(code)
        build.apple(source, 'ios-simulator' if args.udid else 'macos')
        bundle = source / 'build/Eidos.app'
        if args.udid:
            build.run('xcrun', 'simctl', 'install', args.udid, bundle)
            command = ['xcrun', 'simctl', 'launch', args.udid, BUNDLE]
        else:
            command = [bundle / 'Contents/MacOS/Eidos']
        try:
            if args.udid:
                data = Path(build.capture('xcrun', 'simctl', 'get_app_container', args.udid, BUNDLE, 'data')) / 'Documents'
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
                    raise SystemExit('Native overlays check failed')
                return
            result = subprocess.run(command, capture_output=True, text=True, timeout=45)
            print(result.stdout + result.stderr)
            if result.returncode or 'PASS: native overlays' not in result.stdout + result.stderr:
                raise SystemExit('Native overlays check failed')
        finally:
            if args.udid:
                build.run('xcrun', 'simctl', 'uninstall', args.udid, BUNDLE)


if __name__ == '__main__':
    main()
