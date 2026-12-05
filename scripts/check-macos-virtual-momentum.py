#!/usr/bin/env python3
"""Compare virtual scrolling with AppKit using local gesture and momentum events."""
from pathlib import Path
import argparse
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("source", type=Path)
parser.add_argument("--baseline", action="store_true", help="Use the committed VirtualList adapter")
args = parser.parse_args()
source = args.source.resolve()
with tempfile.TemporaryDirectory(prefix="eidos-virtual-momentum-") as directory:
    target = Path(directory) / "app"
    shutil.copytree(source, target, ignore=shutil.ignore_patterns("build"))
    shutil.copy2(ROOT / "include/eidos_ui.h", target / "eidos_ui.h")
    for file in (ROOT / "backends/apple").glob("*.swift"):
        if file.name != "ApplicationNative.swift":
            shutil.copy2(file, target / file.name)
    if args.baseline:
        (target / "VirtualList.swift").write_bytes(subprocess.check_output(
            ["git", "show", "HEAD:backends/apple/VirtualList.swift"], cwd=ROOT))
    shutil.copy2(ROOT / "scripts/VirtualMomentumCheck.swift", target / "VirtualMomentumCheck.swift")
    main = target / "main.swift"
    text, count = re.subn(
        r"  let application = NSApplication.shared.*?  application.run\(\)",
        "  virtualMomentumCheck()", main.read_text(), flags=re.DOTALL,
    )
    if count != 1:
        raise SystemExit("AppKit entry point not found")
    main.write_text(text)
    subprocess.run([sys.executable, str(ROOT / "scripts/build.py"), "macos", str(target)], check=True)
    subprocess.run([str(target / "build/Eidos.app/Contents/MacOS/Eidos")], check=True, timeout=30)
