#!/usr/bin/env python3
"""Stage an independent Chromium runtime with the Eidos engine overlay."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def stage(source, engine, ui, output):
    source, engine, ui, output = (p.resolve() for p in (source, engine, ui, output))
    if output.exists():
        raise ValueError("Preserve the existing runtime; stage only into an absent destination")
    terminal = json.loads((engine / "terminal.json").read_text())
    if (terminal.get("complete") is not True or
            terminal.get("protected_inputs_unchanged") is not True or
            not terminal.get("steps") or
            any(step.get("returncode") != 0 for step in terminal["steps"])):
        raise ValueError("Engine build or protected-input verification has not succeeded")
    required = ["chrome_crashpad_handler", "resources.pak", "chrome_100_percent.pak",
                "chrome_200_percent.pak", "icudtl.dat"]
    required.append("v8_context_snapshot.bin" if (source / "v8_context_snapshot.bin").is_file()
                    else "snapshot_blob.bin")
    files = {name: source / name for name in required}
    files.update({p.name: p for p in source.glob("*.so*")
                  if re.fullmatch(r".+\.so(?:\.\d+)*", p.name)})
    for name in ("locales", "MEIPreload", "IwaKeyDistribution", "default_apps"):
        for path in (source / name).rglob("*"):
            if path.is_file(): files[str(path.relative_to(source))] = path
    for name in ("vk_swiftshader_icd.json", "chrome_sandbox"):
        if (source / name).is_file(): files[name] = source / name
    files.update({"chrome": engine / "chrome", "libui_ozone.so": engine / "libui_ozone.so",
                  "libEidosChromiumUI.so": ui})
    pages = Path(__file__).resolve().parents[3] / "examples/rust-browser/pages"
    files.update({"pages/" + name: pages / name for name in ("first.html", "second.html")})
    if any(not p.is_file() or p.is_symlink() for p in files.values()):
        raise ValueError("Runtime contains missing files or symbolic links")
    if sum(p.stat().st_size for p in files.values()) > 8 * 2**30:
        raise ValueError("Runtime exceeds the reviewed 8 GiB staging bound")
    hashes = {name: digest(path) for name, path in files.items()}
    output.mkdir(parents=True)
    for name, path in files.items():
        destination = output / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["/bin/cp", "-c", "-p", str(path), str(destination)], check=True)
        if destination.stat().st_ino == path.stat().st_ino:
            raise RuntimeError("Runtime copy shares a mutable inode")
        if digest(destination) != hashes[name] or digest(path) != hashes[name]:
            raise RuntimeError(f"Runtime changed while copying: {name}")
    receipt = {"files": hashes, "bytes": sum(p.stat().st_size for p in files.values()),
               "engine_plan_sha256": terminal["plan_sha256"],
               "surface_verified": False}
    (output / "eidos-runtime.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps({"files": len(files), "bytes": receipt["bytes"], "runtime": str(output)}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "engine", "ui", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    stage(args.source, args.engine, args.ui, args.output)
