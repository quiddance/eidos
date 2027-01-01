#!/usr/bin/env python3
"""Check custom buttons with native AppKit or a booted UIKit simulator."""
import argparse
import base64
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time
import build

ROOT = build.ROOT
BUNDLE = "dev.eidos.buttoncheck"
SOURCE = r'''
use eidos::{signal, style, ButtonVariant, Icon, Ui};

fn app() -> Ui {
    let mut ui = Ui::new("Button Check", "dev.eidos.buttoncheck", 360., 600.);
    let count = signal(0);
    let clicked = count.clone();
    let mode = count.clone();
    let button = ui.button_content("Add task", move || clicked.update(|v| *v += 1), |ui| {
        ui.icon(Icon::Add);
        ui.text(|| "Add task".into());
    });
    button.style(move || style! {
        button_variant: match mode.get() {
            0 => ButtonVariant::Prominent,
            1 => ButtonVariant::Plain,
            2 => ButtonVariant::Destructive,
            _ => ButtonVariant::Automatic
        },
        apple::glass: mode.get() == 0,
        enabled: mode.get() < 3
    });
    let warning = count.clone();
    button.button_accessible_hint(move || ["Review first", "Review again", "", ""][warning.get() as usize].into());
    let tip = count.clone();
    button.tooltip(move || ["Add", "Create", "Create", ""][tip.get() as usize].into());
    let name = count.clone();
    button.button_accessible_label(move || if name.get() == 1 { "New task" } else { "Add task" }.into());
    let details = count.clone();
    let state = button.button_state();
    let label = ui.text(move || {
        let s = state.get();
        format!("count={} pressed={} disabled={}", count.get(), s.pressed, s.disabled)
    });
    label.accessibility_heading(2);
    #[cfg(target_os = "macos")]
    {
        label.macos_swiftui_text();
        label.center_text();
        label.style(|| style! {inset_free_text:true, tabular_digits:true});
    }
    let name = details.clone();
    label.text_accessible_label(move || format!("Status {}", name.get()));
    label.accessible_details(|| ("Available".into(), String::new()));
    let source = details.clone();
    let selectable = ui.selectable_text(move || format!("Line {}\n第二 🪴", source.get()));
    selectable.text_accessible_label(|| "Source".into());
    selectable.style(|| style! {font_size: 15.});
    let search = ui.labeled_icon(Icon::Search, "Search");
    let standard = ui.button("Standard", || {});
    for item in [&search, &standard] {
        let detail = details.clone();
        item.accessible_details(move || match detail.get() {
            0 => ("Ready".into(), "More".into()),
            1 => ("Busy".into(), String::new()),
            _ => (String::new(), String::new()),
        });
        let tip = details.clone();
        item.tooltip(move || format!("Pointer {}", tip.get()));
    }
    ui
}
eidos::app!(app);
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--udid', help='Booted iPhone or iPad simulator UDID')
    parser.add_argument('--snapshots', type=Path, help='Save one PNG per native button variant')
    args = parser.parse_args()
    os.environ.setdefault('CARGO_TARGET_DIR', str(ROOT / 'target'))
    build.run('cargo', 'build', '-q', '-p', 'eidos-cli', cwd=ROOT)
    cli = Path(os.environ['CARGO_TARGET_DIR']).resolve() / 'debug/eidos'
    with tempfile.TemporaryDirectory(prefix='eidos-btn-') as directory:
        app = Path(directory).resolve()
        source = app / 'host'
        (app / 'src').mkdir()
        shutil.copyfile(ROOT / 'Cargo.lock', app / 'Cargo.lock')
        (app / 'Cargo.toml').write_text(f'''[package]
name = "eidos-button-fixture"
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
        shutil.copyfile(ROOT / 'scripts/ButtonCheck.swift', source / 'ButtonCheck.swift')
        entry = source / 'main.swift'
        code = entry.read_text()
        if args.udid:
            marker = '  final class ViewController: UIViewController {'
            assert code.count(marker) == 1
            code = code.replace(marker, marker + '''
    override func viewDidAppear(_ animated: Bool) {
      super.viewDidAppear(animated)
      Task { @MainActor in await checkButton(self.host, capture: CAPTURE) }
    }
''')
        else:
            code, count = re.subn(r'  let application = NSApplication.shared.*?  application.run\(\)', '''
  let application = NSApplication.shared
  application.setActivationPolicy(.prohibited)
  let host = EidosHost()
  host.resize(CGSize(width: 360, height: 600))
  Task { @MainActor in await checkButton(host, capture: CAPTURE) }
  application.run()
''', code, flags=re.DOTALL)
            assert count == 1
        entry.write_text(code.replace('CAPTURE', 'true' if args.snapshots else 'false'))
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
                if args.snapshots:
                    args.snapshots.mkdir(parents=True, exist_ok=True)
                    for index in range(4):
                        image = data / f'{index}.png'
                        if image.exists():
                            shutil.copyfile(image, args.snapshots / f'{target}-{index}.png')
                if not value.startswith('PASS'):
                    raise SystemExit('Native button check failed')
                return
            result = subprocess.run(command, capture_output=True, text=True, timeout=45)
            for line in (result.stdout + result.stderr).splitlines():
                if args.snapshots and line.startswith('SNAPSHOT '):
                    _, index, encoded = line.split()
                    args.snapshots.mkdir(parents=True, exist_ok=True)
                    (args.snapshots / f'{target}-{int(index)}.png').write_bytes(base64.b64decode(encoded))
                else:
                    print(line)
            if result.returncode or 'PASS: native buttons' not in result.stdout + result.stderr:
                raise SystemExit('Native button check failed')
        finally:
            if args.udid:
                build.run('xcrun', 'simctl', 'uninstall', args.udid, BUNDLE)


if __name__ == '__main__':
    main()
