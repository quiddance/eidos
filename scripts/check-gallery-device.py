#!/usr/bin/env python3
"""Check live Gallery edits in native controls on a booted iPhone simulator."""
import os
from pathlib import Path
import runpy
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from unittest.mock import patch

import build
import gallery
import gallery_receiver

ROOT = build.ROOT
BUNDLE = "dev.eidos.gallerypreviewcheck"


def monitor(device, nonce, source, tokens, stop, result):
    try:
        directory = build.capture("xcrun", "simctl", "get_app_container", device.id, BUNDLE, "data")
        status = Path(directory.strip()) / "Documents" / f"gallery-{nonce}"
        deadline = time.monotonic() + 120
        original_pid = None
        edited = False
        last = ""
        while not stop.wait(.1):
            if time.monotonic() > deadline:
                raise TimeoutError(f"Gallery simulator timed out. Last status was {last!r}")
            if not status.exists():
                continue
            state = status.read_text()
            if state == last:
                continue
            last = state
            print(state, flush=True)
            pid, message = state.split(" ", 1)
            if original_pid is None:
                original_pid = pid
            if original_pid != pid:
                raise RuntimeError("Gallery restarted during live edit")
            if message == "edit" and not edited:
                replacement = source.with_suffix(".tmp")
                replacement.write_text(source.read_text().replace('"Preview {}', '"Changed {}'))
                replacement.replace(source)
                edited = True
            if message == "tokens" and edited:
                tokens.write_text('{"pad":{"$type":"number","$value":18}}')
            if message == "pass" and edited:
                result.append(f"PASS: UIKit retained Counter / Busy and value 7 in PID {pid}, then incremented to 8 and reloaded tokens")
                break
        else:
            return
    except Exception as error:
        result.append(error)
    os.kill(os.getpid(), signal.SIGINT)


def main():
    requested = sys.argv[1] if len(sys.argv) > 1 else None
    target = sys.argv[2] if len(sys.argv) > 2 else "ios-simulator"
    if target not in ("ios-simulator", "ipados-simulator"):
        raise SystemExit("Choose ios-simulator or ipados-simulator")
    os.environ.setdefault("CARGO_TARGET_DIR", str(ROOT / "target"))
    build.run("cargo", "build", "-q", "-p", "eidos-cli", cwd=ROOT)
    cli = Path(os.environ["CARGO_TARGET_DIR"]).resolve() / "debug/eidos"
    with tempfile.TemporaryDirectory(prefix="eidos-gallery-device-") as tmp:
        app = Path(tmp).resolve()
        (app / "src").mkdir()
        shutil.copyfile(ROOT / "Cargo.lock", app / "Cargo.lock")
        (app / "Cargo.toml").write_text(f'''[package]
name = "eidos-device-fixture"
version = "0.1.0"
edition = "2021"
[lib]
crate-type = ["staticlib", "rlib"]
[dependencies]
eidos = {{path = "{ROOT}/crates/eidos"}}
eidos-story = {{path = "{ROOT}/crates/eidos-story"}}
''')
        tokens = app / "tokens.json"
        tokens.write_text('{"pad":{"$type":"number","$value":8}}')
        source = app / "src/lib.rs"
        fixture = runpy.run_path(str(ROOT / "scripts/check-gallery-watch.py"))["SOURCE"]
        fixture = fixture.replace('ui.button("Increment", move || edit.update(|n| *n += 1));', """
    let button = ui.button_content("Increment", move || edit.update(|n| *n += 1), |ui| {
        ui.icon(eidos::Icon::Add);
        ui.text(|| "Increment".into());
    });
    let status = button.button_state();
    ui.text(move || if status.get().pressed { "Pressed".into() } else { "Released".into() });
""")
        source.write_text(fixture.replace("dev.eidos.reloadcheck", BUNDLE))
        nonce = secrets.token_hex(8)
        stop = threading.Event()
        result = []
        install = gallery_receiver.install
        worker = None
        installed = None

        def instrument(project, target, device, port, secret):
            nonlocal worker, installed
            main = project / "main.swift"
            code = main.read_text()
            marker = "  final class ViewController: UIViewController {"
            if code.count(marker) != 1:
                raise RuntimeError("Cannot find UIKit controller")
            check = (ROOT / "scripts/GalleryDeviceCheck.swift").read_text().replace("STATUS_NONCE", nonce)
            hook = """
    override func viewDidAppear(_ animated: Bool) {
      super.viewDidAppear(animated)
      Task { @MainActor in await checkGallery(self) }
    }
"""
            main.write_text(code.replace(marker, check + "\n" + marker + hook))
            install(project, target, device, port, secret)
            installed = device.id
            worker = threading.Thread(target=monitor, args=(device, nonce, source, tokens, stop, result))
            worker.start()

        argv = ["gallery", str(cli), str(app), "--target", target,
                "--watch", "--tokens", str(tokens), "--bundle-id", BUNDLE]
        if requested:
            argv.extend(["--device", requested])
        try:
            with patch.object(gallery_receiver, "install", instrument), patch.object(sys, "argv", argv):
                gallery.main()
        except KeyboardInterrupt:
            if not result:
                raise
        finally:
            stop.set()
            if worker:
                worker.join()
            if installed:
                subprocess.run(["xcrun", "simctl", "uninstall", installed, BUNDLE], check=True)
        if not result:
            raise SystemExit("Gallery exited before the simulator check completed")
        if isinstance(result[0], Exception):
            raise result[0]
        print(result[0])


if __name__ == "__main__":
    main()
