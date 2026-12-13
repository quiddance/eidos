#!/usr/bin/env python3
"""Build the arm64 Android surface benchmark without installing or launching it."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def main():
    output = ROOT / "build/surfaces/android"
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
                "android",
                "--out",
                source,
            ],
            cwd=ROOT,
            check=True,
        )
        driver = source / "benchmark"
        driver.mkdir()
        for name in ["AndroidBench.java", "android.c"]:
            shutil.copyfile(HERE / name, driver / name)
        metadata = source / "eidos-build.json"
        config = json.loads(metadata.read_text())
        config.setdefault("native", {})["sources"] = ["benchmark"]
        metadata.write_text(json.dumps(config))

        manifest = source / "AndroidManifest.xml"
        uri = "http://schemas.android.com/apk/res/android"
        ET.register_namespace("android", uri)
        tree = ET.parse(manifest)
        app = tree.find("application")
        app.set(f"{{{uri}}}debuggable", "true")
        app.find("activity").set(f"{{{uri}}}name", "dev.eidos.AndroidBench")
        tree.write(manifest, encoding="utf-8")
        env = os.environ.copy()
        if "ANDROID_HOME" in env and not Path(env["ANDROID_HOME"]).is_dir():
            del env["ANDROID_HOME"]  # Use build.py's default SDK location.
        subprocess.run(
            [sys.executable, ROOT / "scripts/build.py", "android", source],
            cwd=ROOT,
            env=env,
            check=True,
        )
        shutil.copyfile(source / "build/Eidos.apk", output / "Eidos.apk")
    print(output / "Eidos.apk")


if __name__ == "__main__":
    main()
