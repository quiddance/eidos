#!/usr/bin/env python3
"""Build the surface benchmark for an Apple simulator without launching it."""

import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=["ios", "ipados"])
    platform = parser.parse_args().platform
    output = ROOT / "build" / "surfaces" / platform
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
                platform,
                "--out",
                source,
            ],
            cwd=ROOT,
            check=True,
        )
        shutil.copyfile(HERE / "UIKit.swift", source / "main.swift")
        with (source / "eidos_ui.h").open("a") as header:
            header.write("""
EidosUi *perf_create(uint32_t kind);
uint64_t perf_tick(uint32_t frame);
int32_t perf_drag(EidosUi *app, uint32_t phase, uint32_t frame);
""")
        metadata = source / "eidos-build.json"
        config = json.loads(metadata.read_text())
        info = config.setdefault("apple", {}).setdefault("info_plist", {})
        info["CADisableMinimumFrameDurationOnPhone"] = True
        info["UIDeviceFamily"] = [1 if platform == "ios" else 2]
        metadata.write_text(json.dumps(config))
        subprocess.run(
            [
                sys.executable,
                ROOT / "scripts/build.py",
                platform + "-simulator",
                source,
            ],
            cwd=ROOT,
            check=True,
        )
        shutil.copytree(
            source / "build/Eidos.app",
            output / "Eidos.app",
            dirs_exist_ok=True,
            symlinks=True,
        )
    print(output / "Eidos.app")


if __name__ == "__main__":
    main()
