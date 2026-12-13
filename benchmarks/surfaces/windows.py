#!/usr/bin/env python3
"""Cross-build the ARM64 WinUI surface benchmark with the Eidos SDK environment."""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from winui import Arm64

from build import rust


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    output = parser.parse_args().output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    sdk = Arm64()
    exe = output / "SurfaceBench.exe"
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
                HERE,
                "--target",
                "windows",
                "--out",
                source,
            ],
            cwd=ROOT,
            check=True,
        )
        library = rust(source, "aarch64-pc-windows-msvc", env=sdk.rust_env())
        obj = Path(work) / "driver.obj"
        sdk.compile(HERE / "windows.cpp", obj, [source])
        sdk.link(exe, [obj, library], console=True)
    print(exe)


if __name__ == "__main__":
    main()
