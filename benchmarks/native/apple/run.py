#!/usr/bin/env python3
"""Run native and Eidos CPU comparisons inside a generated Apple app."""

from pathlib import Path
import argparse, json, re, shutil, subprocess, sys, tempfile

ROOT = Path(__file__).resolve().parents[3]
p = argparse.ArgumentParser()
p.add_argument("source", type=Path)
p.add_argument("output", type=Path)
p.add_argument("--udid")
args = p.parse_args()
sys.path.insert(0, str(ROOT / "scripts"))
from benchmark_environment import environment

source = args.source.resolve()
config = json.loads((source / "eidos-build.json").read_text())
normal = source / "build/Eidos.app"
if args.udid and not normal.is_dir():
    raise SystemExit("Build the normal app before simulator comparison")
env = environment(
    "ios-simulator" if args.udid else "macos",
    args.udid or "host",
    "UIKit/CoreGraphics" if args.udid else "AppKit/CoreGraphics",
)
with tempfile.TemporaryDirectory(prefix="eidos-apple-comparison-") as temp:
    target = Path(temp) / "app"
    shutil.copytree(source, target, ignore=shutil.ignore_patterns("build"))
    for file in (ROOT / "backends/apple").glob("*.swift"):
        if file.name == "ApplicationNative.swift": continue
        shutil.copy2(file, target / file.name)
    for name in ["Baseline.swift", "Comparison.swift"]:
        shutil.copy2(Path(__file__).with_name(name), target / name)
    main = target / "main.swift"
    text = main.read_text()
    if args.udid:
        marker = "      window.makeKeyAndVisible()"
        if marker not in text:
            raise SystemExit("Missing UIKit app launch")
        text = text.replace(
            marker,
            marker + "\n      DispatchQueue.main.async { runComparisons(); exit(0) }",
        )
    else:
        text, n = re.subn(
            r"  let application = NSApplication.shared.*?  application.run\(\)",
            lambda _: "  _ = NSApplication.shared\n  runComparisons()",
            text,
            flags=re.DOTALL,
        )
        if n != 1:
            raise SystemExit("Missing AppKit entry point")
    main.write_text(text)
    subprocess.run(
        [
            sys.executable,
            str(ROOT / "scripts/build.py"),
            "ios-simulator" if args.udid else "macos",
            str(target),
        ],
        check=True,
    )
    if args.udid:
        subprocess.run(
            ["xcrun", "simctl", "terminate", args.udid, config["identifier"]],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        subprocess.run(
            ["xcrun", "simctl", "install", args.udid, str(target / "build/Eidos.app")],
            check=True,
        )
        try:
            result = subprocess.run(
                [
                    "xcrun",
                    "simctl",
                    "launch",
                    "--console",
                    args.udid,
                    config["identifier"],
                ],
                text=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                timeout=600,
            )
        finally:
            subprocess.run(
                ["xcrun", "simctl", "terminate", args.udid, config["identifier"]],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            subprocess.run(
                ["xcrun", "simctl", "install", args.udid, str(normal)], check=True
            )
    else:
        result = subprocess.run(
            [str(target / "build/Eidos.app/Contents/MacOS/Eidos")],
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=600,
        )
    if result.returncode:
        print(result.stdout)
        raise SystemExit(result.returncode)
    line = next(
        (
            line.removeprefix("EIDOS_BENCH_FILE ")
            for line in result.stdout.splitlines()
            if line.startswith("EIDOS_BENCH_FILE ")
        ),
        None,
    )
    if line is None:
        print(result.stdout)
        raise SystemExit("Missing benchmark output")
    if args.udid:
        container = Path(
            subprocess.check_output(
                [
                    "xcrun",
                    "simctl",
                    "get_app_container",
                    args.udid,
                    config["identifier"],
                    "data",
                ],
                text=True,
            ).strip()
        )
        file = container / "Library/Caches/eidos-native-comparison.json"
    else:
        file = Path(line)
    data = json.loads(file.read_text())
    env["swift"] = subprocess.check_output(
        ["xcrun", "swiftc", "--version"], text=True
    ).strip()
    if args.udid:
        inventory = json.loads(
            subprocess.check_output(
                ["xcrun", "simctl", "list", "devices", "--json"], text=True
            )
        )
        for runtime, devices in inventory["devices"].items():
            for device in devices:
                if device["udid"] == args.udid:
                    env.update(device_name=device["name"], os=runtime)
    env["autorelease_pool"] = "per-sample drain included in elapsed; per-workload lifetime pool"
    for name in ["baseline", "eidos"]:
        data[name]["environment"] = {**env, **data.get("native_environment", {})}
    data["platform"] = "ios-simulator" if args.udid else "macos"
    data["device"] = args.udid or "host"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(data, indent=2) + "\n")
    print(args.output)
