"""Capture reproducible source/toolchain metadata for native CPU comparisons."""

from pathlib import Path
import hashlib, platform, subprocess

ROOT = Path(__file__).resolve().parents[1]


def output(*args):
    return subprocess.check_output(args, cwd=ROOT, text=True, encoding="utf-8").strip()


def environment(target, device, toolkit):
    paths = []
    for folder in [
        "crates",
        "backends",
        "examples/rust-native-bench",
        "benchmarks/native",
        "scripts",
    ]:
        paths.extend(
            p
            for p in (ROOT / folder).rglob("*")
            if p.is_file()
            and "__pycache__" not in p.parts
            and p.suffix not in [".pyc", ".json"]
        )
    paths.extend(
        ROOT / name for name in ["include/eidos_ui.h", "Cargo.lock", "Cargo.toml"]
    )
    digest = hashlib.sha256()
    for path in sorted(paths):
        digest.update(str(path.relative_to(ROOT)).encode())
        digest.update(b"\0")
        digest.update(path.read_bytes())
    return {
        "device": device,
        "os": platform.platform(),
        "architecture": platform.machine(),
        "platform": target,
        "toolkit": toolkit,
        "build_mode": "release",
        "native_optimization": "-O Swift; -O2 C/JNI; Java release dex",
        "rust": output("rustc", "--version"),
        "revision": output("git", "rev-parse", "HEAD"),
        "dirty": bool(output("git", "status", "--porcelain")),
        "source_fingerprint": digest.hexdigest(),
        "clock": "monotonic nanoseconds",
        "presentation_measured": False,
        "attachment": "both list roots detached; main-thread native controls",
        "viewport": [360, 480],
        "font_size": 14,
        "font": "native system",
        "padding": 4,
        "overscan": 2,
        "native_view_scope": "row holders, padded columns, text labels and list viewport; excludes toolkit scroll document/chrome and outer application roots",
    }
