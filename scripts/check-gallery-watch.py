#!/usr/bin/env python3
"""Exercise real incremental builds, swaps and UI state in one offscreen AppKit window."""
from pathlib import Path
import os
import shutil
import sys
import tempfile

import build
import gallery

ROOT = build.ROOT
SOURCE = '''
use eidos::{signal, Signal, Ui, DesignTokens};
use eidos_story::{Gallery, StoryProps};

#[derive(StoryProps)]
struct Props { value: Signal<u32> }

fn render(ui: &mut Ui, props: &Props) {
    let value = props.value.clone();
    let edit = value.clone();
    let tokens = ui.tokens();
    ui.text(move || format!("Preview {} · {}", value.get(), tokens.number("pad").unwrap()));
    ui.button("Increment", move || edit.update(|n| *n += 1));
}

fn app() -> Ui {
    let mut ui = Ui::new("Reload", "dev.eidos.reloadcheck", 960., 640.);
    let mut theme = DesignTokens::new();
    theme.set_color_scheme(Some(eidos::ColorScheme::Light));
    theme.set("pad", 8.);
    theme.set("radius/card", 12.);
    let mut night = theme.clone();
    night.set_color_scheme(Some(eidos::ColorScheme::Dark));
    night.set("pad", 24.);
    Gallery::new().theme("Day", theme).theme("Night", night)
        .collection("Start", |g| { g.component("Home", |ui, _| { ui.text(|| "Welcome".into()); }).variant("First", || ()); })
        .collection("Controls", |g| {
            g.component("Counter", render).id("counter")
                .guide("Count button presses.", "let count = signal(0u32);")
                .variant("Initial", || Props { value: signal(2) })
                .variant("Busy", || Props { value: signal(6) });
        })
        .mount(&mut ui);
    ui
}
eidos::app!(app);
'''

def main():
    if sys.platform != "darwin":
        raise SystemExit("This check requires AppKit")
    build.run("cargo", "build", "-q", "-p", "eidos-cli", cwd=ROOT)
    cli = Path(os.getenv("CARGO_TARGET_DIR", ROOT / "target")) / "debug/eidos"
    with tempfile.TemporaryDirectory(prefix="eidos-watch-check-") as tmp:
        folder = Path(tmp).resolve()
        app = folder / "fixture"
        (app / "src").mkdir(parents=True)
        manifest = app / "Cargo.toml"
        shutil.copyfile(ROOT / "Cargo.lock", app / "Cargo.lock")
        manifest.write_text(f'''[package]
name = "eidos-watch-fixture"
version = "0.1.0"
edition = "2021"
[lib]
crate-type = ["staticlib", "rlib"]
[dependencies]
eidos = {{path = "{ROOT}/crates/eidos"}}
eidos-story = {{path = "{ROOT}/crates/eidos-story"}}
''')
        (app / "src/lib.rs").write_text(SOURCE.replace('.id("counter")', ''))
        inserted = SOURCE.replace('.collection("Start"', '''
        .collection("Added", |g| {
            g.component("Sibling", render).variant("Other", || Props {value:signal(0)});
        })
        .collection("Start"''')
        inserted = inserted.replace('"Controls"', '"Inputs"').replace(
            '.variant("Initial"', '.variant("Extra", || Props { value: signal(5) }).variant("Initial"')
        (folder / "inserted").write_text(inserted)
        moved = SOURCE.replace('"Controls"', '"Moved"').replace('"Counter"', '"Renamed"').replace('"Preview {}', '"Changed {}')
        (folder / "moved").write_text(moved.replace("radius/card", "radius/tile"))
        removed = inserted[:inserted.index('.collection("Inputs"')] + inserted[inserted.index('.mount(&mut ui)'):]
        (folder / "removed").write_text(removed)
        tokens = folder / "tokens.json"
        tokens.write_text('{"pad":{"$type":"number","$value":10}}')
        project = folder / "macos"
        build.run(cli, "build", manifest, "--target", "macos", "--out", project)
        main = project / "main.swift"
        code = main.read_text().replace('window.makeKeyAndOrderFront(nil)\n      host.layout()', 'host.layout()')
        code = code.replace('NSApp.activate(ignoringOtherApps: true)', 'Task { @MainActor in await storyCheck(self) }')
        main.write_text(code.replace('application.setActivationPolicy(.regular)', 'application.setActivationPolicy(.prohibited)'))
        shutil.copyfile(ROOT / "scripts/StoryWatchCheck.swift", project / "StoryWatchCheck.swift")
        executable = gallery.shell(project, "macos")
        env = dict(os.environ, EIDOS_STORY_DIR=str(folder), EIDOS_STORY_TOKENS=str(tokens))
        os.environ.setdefault("CARGO_TARGET_DIR", str(ROOT / "target"))
        return gallery.watch(manifest, folder, "macos", executable, env)

if __name__ == "__main__":
    sys.exit(main())
