"""Validate the complete surface suite before summarizing nanosecond samples."""

import argparse
import json
from math import ceil
from pathlib import Path

KINDS = (
    "Sparse labels",
    "Opacity",
    "Resize",
    "Keyed reorder",
    "Nested springs",
    "Mount / remove",
    "Canvas drag",
    "Multiline text",
)
PLATFORMS = ("windows", "ios", "ipados", "android", "linux")


def percentiles(times):
    ms = sorted(ns / 1e6 for ns in times)
    return {f"p{p}": ms[ceil(p * len(ms) / 100) - 1] for p in (50, 95, 99)}


def summarize(path):
    result = {"root": {}, "embedded": {}, "native": {}}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if not line.strip():
            continue
        row = json.loads(line)
        kind = row["kind"]
        mode = (
            "native" if row.get("native") else "embedded" if row["embedded"] else "root"
        )
        if (
            kind not in range(8)
            or (mode == "native" and kind != 2)
            or KINDS[kind] in result[mode]
        ):
            raise ValueError(f"{path}: invalid or repeated case {kind} {mode}")
        for key in ("ns", "gap"):
            if len(row[key]) != 120 or not all(
                isinstance(t, int) and t > 0 for t in row[key]
            ):
                raise ValueError(f"{path}: invalid {key} data in {kind} {mode}")
        summary = {
            "work_ms": percentiles(row["ns"]),
            "interval_ms": percentiles(row["gap"]),
            "over_120_hz": sum(t * 120 > 1_000_000_000 for t in row["ns"]),
            "over_60_hz": sum(t * 60 > 1_000_000_000 for t in row["ns"]),
        }
        for key in ("rendered_ns", "late", "frame_ns", "presentation_gap_ns"):
            if row.get(key):
                summary[key] = {"count": len(row[key]), "ms": percentiles(row[key])}
        result[mode][KINDS[kind]] = summary
    if [len(cases) for cases in result.values()] != [8, 8, 1]:
        raise ValueError(f"{path}: incomplete benchmark")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    folder = parser.parse_args().directory
    series = {
        platform: summarize(folder / (platform + ".jsonl")) for platform in PLATFORMS
    }
    if (folder / "macos.jsonl").exists():
        series["macos"] = summarize(folder / "macos.jsonl")
    (folder / "summary.json").write_text(json.dumps(series, indent=2) + "\n")
    for name, modes in series.items():
        print(name)
        for mode, cases in modes.items():
            print(mode, *[f"{stats['work_ms']['p95']:.2f}" for stats in cases.values()])


if __name__ == "__main__":
    main()
