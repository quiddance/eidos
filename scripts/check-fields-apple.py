#!/usr/bin/env python3
"""Check search, numeric fields, accessibility, tooltips, segments and badges with native AppKit or a booted UIKit simulator."""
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
BUNDLE = "dev.eidos.fieldscheck"
SOURCE = r'''
use eidos::*;
fn app() -> Ui {
    let mut ui = Ui::new("Fields", "dev.eidos.fieldscheck", 360., 600.);
    let email = signal(String::new());
    ui.field(
        Field::new("Email")
            .description("Hint")
            .required(true)
            .error(|| Some("Bad address".to_string())),
        |ui, label| ui.input(label, email.clone()),
    );
    let number = signal(3_i32);
    ui.number_field("Count", number.clone());
    ui.number_field("Unsigned", signal(8_u32));
    let query = signal(String::new());
    ui.search_field("Find", query.clone()).on_submit(|| {});
    ui.icon_button("Add task", Icon::Add, || {})
        .tooltip(|| "Add a task".to_string());
    let choice = signal(ChoiceState {
        items: vec![
            Choice {
                key: "a".into(),
                label: "One".into(),
            },
            Choice {
                key: "b".into(),
                label: "Two".into(),
            },
        ],
        selected: Some("a".into()),
    });
    ui.segmented_control("Mode", choice.clone());
    let next = choice.clone();
    let reset = query.clone();
    ui.button("Update", move || reset.set("office".into()));
    ui.badge(move || {
        format!(
            "{} {} {}",
            number.get(),
            query.get(),
            next.get().selected.unwrap_or_default()
        )
    });
    ui.button("Empty", move || {
        choice.set(ChoiceState {
            items: vec![],
            selected: None,
        })
    });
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
    with tempfile.TemporaryDirectory(prefix='eidos-fields-') as directory:
        app = Path(directory).resolve()
        source = app / 'host'
        (app / 'src').mkdir()
        shutil.copyfile(ROOT / 'Cargo.lock', app / 'Cargo.lock')
        (app / 'Cargo.toml').write_text(f'''[package]
name = "eidos-fields-fixture"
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
        shutil.copyfile(ROOT / 'scripts/FieldsCheck.swift', source / 'FieldsCheck.swift')
        entry = source / 'main.swift'
        code = entry.read_text()
        if args.udid:
            marker = '  final class ViewController: UIViewController {'
            assert code.count(marker) == 1
            code = code.replace(marker, marker + '''
    override func viewDidAppear(_ animated: Bool) {
      super.viewDidAppear(animated)
      Task { @MainActor in await checkFields(self.host) }
    }
''')
        else:
            code, count = re.subn(r'  let application = NSApplication.shared.*?  application.run\(\)', '''
  let application = NSApplication.shared
  application.setActivationPolicy(.prohibited)
  let host = EidosHost()
  host.resize(CGSize(width: 360, height: 600))
  Task { @MainActor in await checkFields(host) }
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
                    raise SystemExit('Native fields check failed')
                return
            result = subprocess.run(command, capture_output=True, text=True, timeout=45)
            print(result.stdout + result.stderr)
            if result.returncode or 'PASS: native fields' not in result.stdout + result.stderr:
                raise SystemExit('Native fields check failed')
        finally:
            if args.udid:
                build.run('xcrun', 'simctl', 'uninstall', args.udid, BUNDLE)


if __name__ == '__main__':
    main()
