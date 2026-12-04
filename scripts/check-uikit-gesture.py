#!/usr/bin/env python3
"""Swipe only inside the list rectangle reported by the dedicated test app."""

from pathlib import Path
import argparse, json, shutil, subprocess, sys, tempfile, time

ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser()
p.add_argument("source", type=Path)
p.add_argument("udid")
args = p.parse_args()
source = args.source.resolve()
config = json.loads((source / "eidos-build.json").read_text())
identifier = config["identifier"]
normal = source / "build/Eidos.app"
if not normal.is_dir():
    raise SystemExit("Build normal app first")


def sim(*args_, **kw):
    return subprocess.run(["xcrun", "simctl", *args_], check=True, **kw)


with tempfile.TemporaryDirectory(prefix="eidos-uikit-pan-") as temp:
    target = Path(temp) / "app"
    shutil.copytree(source, target, ignore=shutil.ignore_patterns("build"))
    for file in (ROOT / "backends/apple").glob("*.swift"):
        if file.name == "ApplicationNative.swift": continue
        shutil.copy2(file, target / file.name)
    shutil.copy2(
        ROOT / "scripts/UIKitGestureCheck.swift", target / "GestureCheck.swift"
    )
    main = target / "main.swift"
    text = main.read_text()
    marker = "  final class ViewController: UIViewController {"
    text = text.replace(
        marker,
        marker
        + "\n    override func viewDidAppear(_ animated:Bool) { super.viewDidAppear(animated); DispatchQueue.main.async { featureCheck(self.host) } }",
    )
    main.write_text(text)
    subprocess.run(
        [sys.executable, str(ROOT / "scripts/build.py"), "ios-simulator", str(target)],
        check=True,
    )
    subprocess.run(
        ["xcrun", "simctl", "terminate", args.udid, identifier],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    sim("install", args.udid, str(target / "build/Eidos.app"))
    container = (
        Path(
            subprocess.check_output(
                ["xcrun", "simctl", "get_app_container", args.udid, identifier, "data"],
                text=True,
            ).strip()
        )
        / "Library/Caches"
    )
    ready = container / "eidos-gesture-ready.json"
    result = container / "eidos-gesture-result.json"
    ready.unlink(missing_ok=True)
    result.unlink(missing_ok=True)
    try:
        process = subprocess.Popen(
            ["xcrun", "simctl", "launch", "--console", args.udid, identifier],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        deadline = time.monotonic() + 30
        while not ready.exists() and time.monotonic() < deadline:
            time.sleep(0.1)
        if not ready.exists():
            raise RuntimeError("App did not report its list rectangle")
        state = json.loads(ready.read_text())
        x, y, w, h = state["frame"]
        if w < 50 or h < 50:
            raise RuntimeError("List is not large enough for a scoped gesture")
        subprocess.run(
            [
                "/opt/homebrew/bin/idb",
                "ui",
                "swipe",
                str(round(x + w * 0.5)),
                str(round(y + h * 0.75)),
                str(round(x + w * 0.5)),
                str(round(y + h * 0.25)),
                "--duration",
                "0.4",
                "--udid",
                args.udid,
                "--reason",
                "Test only the dedicated virtual list inside its app-reported rectangle",
            ],
            check=True,
        )
        output, _ = process.communicate(timeout=25)
        print(output)
        if process.returncode or not result.exists():
            raise RuntimeError("Native pan check failed")
        print(result.read_text())
    finally:
        subprocess.run(
            ["xcrun", "simctl", "terminate", args.udid, identifier],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        sim("install", args.udid, str(normal))
