#!/usr/bin/env python3
"""Build the macOS surface benchmark without launching it."""

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def main():
    output = ROOT / "build" / "surfaces" / "macos"
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as work:
        source = Path(work) / "generated"
        subprocess.run(
            [
                "cargo",
                "run",
                "-q",
                "-p",
                "eidos-cli",
                "--",
                "build",
                HERE / "Cargo.toml",
                "--target",
                "macos",
                "--out",
                source,
            ],
            cwd=ROOT,
            check=True,
        )
        shutil.copyfile(HERE / "AppKit.swift", source / "main.swift")
        with (source / "eidos_ui.h").open("a") as header:
            header.write("""
EidosUi *perf_create(uint32_t kind);
uint64_t perf_tick(uint32_t frame);
int32_t perf_drag(EidosUi *app, uint32_t phase, uint32_t frame);
""")
        subprocess.run(
            [sys.executable, ROOT / "scripts/build.py", "macos", source],
            cwd=ROOT,
            check=True,
        )
        shutil.copytree(
            source / "build/Eidos.app",
            output / "Eidos.app",
            dirs_exist_ok=True,
            symlinks=True,
        )
    print(output / "Eidos.app/Contents/MacOS/Eidos")


if __name__ == "__main__":
    main()
