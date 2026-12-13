#!/usr/bin/env python3
"""Compare AppKit multiline measurement with and without reuse during visible resizing."""

import argparse
import json
import math
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def build(output):
    source = output / "native"
    subprocess.run(
        [
            "cargo",
            "run",
            "-q",
            "-p",
            "eidos-cli",
            "--",
            "build",
            "examples/rust-native-bench",
            "--target",
            "macos",
            "--out",
            source,
        ],
        cwd=ROOT,
        check=True,
    )
    shutil.copyfile(Path(__file__).with_name("Resize.swift"), source / "main.swift")
    # Instrument the generated host only. Both paths use the same binary and window.
    host = source / "EidosHost.swift"
    code = host.read_text()
    for site, replacement in [
        (
            "let isLabel = host.kinds[id] == 2",
            "let isLabel = ResizeProbe.reuse && host.kinds[id] == 2",
        ),
        (
            "size = previous.size",
            "ResizeProbe.hits += 1\n            size = previous.size",
        ),
        (
            "size = field.cell!.cellSize(",
            "ResizeProbe.measurements += 1\n            size = field.cell!.cellSize(",
        ),
    ]:
        if code.count(site) != 1:
            raise RuntimeError(f"Check AppKit measurement probe at {site}")
        code = code.replace(site, replacement)
    host.write_text(code)
    subprocess.run(
        [sys.executable, ROOT / "scripts/build.py", "macos", source],
        cwd=ROOT,
        check=True,
    )
    return source / "build/Eidos.app/Contents/MacOS/Eidos"


def summarize(data):
    trials = data["trials"]
    if data["verifiedWidths"] != 41 or [t["reuse"] for t in trials] != [
        False,
        True,
        True,
        False,
    ]:
        raise ValueError("Missing resize trials or width coverage")
    result = {}
    for reuse in [False, True]:
        rows = [r for t in trials if t["reuse"] == reuse for r in t["rows"]]
        if (
            len(rows) != data["samples"] * 2
            or len({r["labelHeight"] for r in rows}) < 2
        ):
            raise ValueError("Expected all samples and a wrapping transition")
        if any(
            r["measurements"] < data["labels"] or bool(r["hits"]) != reuse for r in rows
        ):
            raise ValueError("Unexpected measurement counts")
        summary = {
            "samples": len(rows),
            "over_120hz_budget": sum(r["totalMs"] > 1000 / 120 for r in rows),
            "past_target": sum(r["lateMs"] > 0 for r in rows),
        }
        for key in [
            "totalMs",
            "hostMs",
            "windowMs",
            "appKitMs",
            "intervalMs",
            "measurements",
            "hits",
        ]:
            values = sorted(r[key] for r in rows)
            summary[key] = {
                f"p{p}": values[math.ceil(len(values) * p / 100) - 1]
                for p in (50, 95, 99)
            }
        result["reuse" if reuse else "baseline"] = summary
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--samples", type=int, default=240)
    parser.add_argument("--labels", type=int, default=60)
    parser.add_argument("--prepare-only", action="store_true")
    args = parser.parse_args()
    if args.samples < 80 or not 1 <= args.labels <= 10000:
        parser.error("Use at least 80 samples and 1–10,000 labels")
    output = args.directory.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if (output / "native").exists():
        parser.error("Choose a fresh output directory")
    executable = build(output)
    raw = output / "raw.json"
    command = [str(executable), str(raw), str(args.labels), str(args.samples)]
    (output / "launch.json").write_text(json.dumps(command, indent=2) + "\n")
    if not args.prepare_only:
        subprocess.run(command, check=True, timeout=max(120, args.samples * 4))
        result = summarize(json.loads(raw.read_text()))
        (output / "summary.json").write_text(json.dumps(result, indent=2) + "\n")
        for name, metrics in result.items():
            print(
                name,
                "p95 ms",
                round(metrics["totalMs"]["p95"], 3),
                "past target",
                metrics["past_target"],
                "/",
                metrics["samples"],
            )


if __name__ == "__main__":
    main()
