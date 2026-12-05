#!/usr/bin/env python3
"""Run native and Eidos CPU comparisons inside a generated Apple app."""

from pathlib import Path
import argparse, json, re, shutil, subprocess, sys, tempfile

ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser()
p.add_argument("source", type=Path)
p.add_argument("--udid")
p.add_argument("--image", type=Path)
args = p.parse_args()
sys.path.insert(0, str(ROOT / "scripts"))
from benchmark_environment import environment

source = args.source.resolve()
config = json.loads((source / "eidos-build.json").read_text())
normal = source / "build/Eidos.app"
if args.udid and not normal.is_dir():
    raise SystemExit("Build the normal app before simulator comparison")
with tempfile.TemporaryDirectory(prefix="eidos-apple-comparison-") as temp:
    target = Path(temp) / "app"
    shutil.copytree(source, target, ignore=shutil.ignore_patterns("build"))
    for file in (ROOT / "backends/apple").glob("*.swift"):
        if file.name == "ApplicationNative.swift": continue
        shutil.copy2(file, target / file.name)
    shutil.copy2(
        ROOT / "scripts/VirtualDrawingCheck.swift", target / "FeatureCheck.swift"
    )
    shutil.copy2(ROOT / "scripts/VirtualKeyboardCheck.swift", target / "VirtualKeyboardCheck.swift")
    main = target / "main.swift"
    text = main.read_text()
    if args.udid:
        marker = "  final class ViewController: UIViewController {"
        text = text.replace(
            marker,
            marker
            + "\n    override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); Task { @MainActor in if let list = self.host.views.values.first(where: { $0 is NativeVirtualList }) as? NativeVirtualList { await virtualKeyboardCheck(self.host, list) }; featureCheck(self.host); exit(0) } }",
        )
    else:
        text, n = re.subn(
            r"  let application = NSApplication.shared.*?  application.run\(\)",
            lambda _: (
                "  _ = NSApplication.shared\n  let checkHost=EidosHost()\n  let size=eidos_ui_initial_size(checkHost.app)\n  checkHost.root.frame=CGRect(x:0,y:0,width:CGFloat(size.width),height:CGFloat(size.height))\n  checkHost.layout()\n  featureCheck(checkHost)"
            ),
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
    print(result.stdout)
    if args.image:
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
            image = container / "Library/Caches/eidos-feature.png"
        else:
            image = Path(
                next(
                    line.removeprefix("FEATURE_IMAGE ")
                    for line in result.stdout.splitlines()
                    if line.startswith("FEATURE_IMAGE ")
                )
            )
        shutil.copy2(image, args.image)
    if "PASS: native" not in result.stdout:
        raise SystemExit("Missing native feature check")
