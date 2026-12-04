#!/usr/bin/env python3
"""Summarize native update/bitmap elapsed samples without inferring frame presentation."""
import argparse
import json
import math
from pathlib import Path


def statistics(raw):
    if not raw or any(isinstance(v, bool) or not isinstance(v, (int, float))
                      or not math.isfinite(v) or v < 0 for v in raw):
        raise ValueError("raw samples must be a nonempty array of finite nonnegative durations")
    ordered = sorted(raw)
    def percentile(p):
        return ordered[max(0, math.ceil(len(ordered) * p) - 1)]
    return {"count": len(raw), "p50_ns": percentile(.50), "p95_ns": percentile(.95),
            "p99_ns": percentile(.99), "max_ns": ordered[-1]}


def normalize(platform, source, document):
    if "baseline" in document and "eidos" in document:
        rows = []
        for role in ("baseline", "eidos"):
            child = dict(document[role])
            child.setdefault("environment", document.get("environment"))
            rows.extend(normalize(platform, f"{source}#{role}", child))
        return rows
    if document.get("unit") != "ns":
        raise ValueError(f"{source}: expected unit ns")
    implementation = document.get("implementation")
    if not isinstance(implementation, str) or not implementation:
        raise ValueError(f"{source}: missing implementation")
    common = {"platform": platform, "source": str(source), "implementation": implementation,
              "warmup": document.get("warmup"), "environment": document.get("environment"),
              "presentation_measured": False}
    rows = []
    for workload in ("list", "drawing"):
        for case in document.get(workload, []):
            # Update and bitmap replay are separate measurements. Do not add their percentiles.
            streams = [("raw", "native_view_update_cpu" if workload == "list" else "offscreen_bitmap_replay_cpu"),
                       ("update_raw", "retained_list_update_cpu"),
                       ("raw_update", "retained_list_update_cpu")]
            for field, kind in streams:
                if field not in case:
                    continue
                raw = case[field]
                metadata = {k: v for k, v in case.items() if k not in {"raw", "update_raw", "raw_update"}}
                row = dict(metadata, **common, workload=workload, measurement_kind=(case.get("measurement_kind", kind) if field == "raw" else kind),
                           operation=case.get("operation", "replay" if field == "raw" else "update"),
                           size=case.get("records", case.get("groups")),
                           dimensions=case.get("viewport", case.get("bitmap")),
                           raw_ns=raw, statistics=statistics(raw))
                for metric in ("draw_ops", "max_mounted_rows", "max_mounted_controls"):
                    if metric in case:
                        row[metric] = case[metric]
                rows.append(row)
    return rows


def aggregate(inputs):
    results = []
    for platform, source, document in inputs:
        results.extend(normalize(platform, source, document))
    groups = {}
    for row in results:
        environment = row["environment"]
        if not environment:
            continue
        fingerprint = json.dumps(environment, sort_keys=True, separators=(",", ":"))
        key = (row["platform"], row["workload"], row["measurement_kind"], row["operation"],
               row["size"], tuple(row["dimensions"] or []), fingerprint)
        groups.setdefault(key, []).append(row)
    comparisons = []
    for key, rows in groups.items():
        eidos = [r for r in rows if "eidos" in r["implementation"].lower()]
        native = [r for r in rows if "eidos" not in r["implementation"].lower()]
        if len(eidos) != 1 or len(native) != 1:
            continue  # Ambiguous or unmatched runs remain available as raw results.
        a, b = eidos[0], native[0]
        ratios = {p: a["statistics"][p] / b["statistics"][p] if b["statistics"][p] else None
                  for p in ("p50_ns", "p95_ns", "p99_ns")}
        comparisons.append({"platform": key[0], "workload": key[1], "measurement_kind": key[2],
                            "operation": key[3], "size": key[4], "dimensions": list(key[5]),
                            "environment": a["environment"],
                            "eidos_source": a["source"], "native_source": b["source"],
                            "eidos_over_native": ratios})
    return {"schema_version": 1, "unit": "ns", "percentile_method": "nearest_rank",
            "measurement_scope": "Monotonic elapsed time around UI-thread update/layout or offscreen bitmap replay; includes scheduling delays, not frame presentation",
            "presentation_measured": False, "refresh_rate_verified": None,
            "results": results, "comparisons": comparisons}


def markdown_report(report):
    lines = ["# Native update and bitmap comparison", "",
             "Durations measure elapsed time around UI-thread update/layout or offscreen bitmap replay, including scheduling delays. Frame presentation and refresh-rate guarantees are unverified.", "",
             "| Platform | Implementation | Workload / operation | Count | p50 ms | p95 ms | p99 ms |",
             "| --- | --- | --- | ---: | ---: | ---: | ---: |"]
    for row in report["results"]:
        stats = row["statistics"]
        label = f'{row["workload"]} / {row["operation"]} ({row["measurement_kind"]})'
        lines.append(f'| {row["platform"]} | {row["implementation"]} | {label} | {row["size"]} | '
                     f'{stats["p50_ns"] / 1e6:.3f} | {stats["p95_ns"] / 1e6:.3f} | {stats["p99_ns"] / 1e6:.3f} |')
    lines += ["", "Ratios below are Eidos divided by native; above 1 means Eidos took longer. Only matching environment metadata and workloads are compared.", "",
              "| Platform | Workload / operation | Count | p50 ratio | p95 ratio | p99 ratio |",
              "| --- | --- | ---: | ---: | ---: | ---: |"]
    for row in report["comparisons"]:
        values = ["unavailable" if value is None else f"{value:.3f}×" for value in row["eidos_over_native"].values()]
        lines.append(f'| {row["platform"]} | {row["workload"]} / {row["operation"]} ({row["measurement_kind"]}) | {row["size"]} | ' + " | ".join(values) + " |")
    if not report["comparisons"]:
        lines += ["", "No matched runs with environment metadata were available for ratios."]
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", nargs="+", metavar="PLATFORM=JSON")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--markdown", type=Path, help="also write a compact Markdown table")
    args = parser.parse_args()
    inputs = []
    for spec in args.inputs:
        if "=" not in spec:
            parser.error("each input needs an explicit PLATFORM=JSON path")
        platform, path = spec.split("=", 1)
        if platform not in {"macos", "ios", "ipados", "android", "windows", "linux"}:
            parser.error(f"unknown platform: {platform}")
        with Path(path).open() as file:
            inputs.append((platform, path, json.load(file)))
    try:
        result = aggregate(inputs)
    except ValueError as error:
        parser.error(str(error))
    args.output.write_text(json.dumps(result, indent=2, allow_nan=False) + "\n")
    if args.markdown:
        args.markdown.write_text(markdown_report(result))


if __name__ == "__main__":
    main()
