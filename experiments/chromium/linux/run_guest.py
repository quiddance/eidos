#!/usr/bin/env python3
"""Install a host-built runtime in a dedicated guest directory and launch it."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import time


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify_runtime(directory):
    manifest = json.loads((directory / "eidos-runtime.json").read_text())
    expected = {"eidos-runtime.json"}
    for name, digest in manifest["files"].items():
        relative = Path(name)
        if relative.is_absolute() or ".." in relative.parts or str(relative) != name:
            raise ValueError("Unsafe runtime manifest path")
        expected.add(name)
        expected.update(str(parent) for parent in relative.parents if str(parent) != ".")
        path = directory / relative
        if path.is_symlink() or not path.is_file() or sha(path) != digest:
            raise ValueError(f"Runtime artifact mismatch: {path}")
    actual = {str(path.relative_to(directory)) for path in directory.rglob("*")}
    if directory.is_symlink() or actual != expected:
        raise ValueError("Runtime contains unknown files or directories")
    if any(path.is_symlink() or path.stat().st_uid != os.getuid()
           for path in directory.rglob("*")):
        raise ValueError("Runtime contains unknown ownership or symbolic links")
    return manifest


def retired(destination):
    snapshots = []
    receipt_path = destination / "launch.json"
    previous = json.loads(receipt_path.read_text()) if receipt_path.exists() else {}
    for _ in range(2):
        live = []
        for path in Path("/proc").iterdir():
            if not path.name.isdecimal(): continue
            try:
                fields = (path / "stat").read_text().rsplit(")", 1)[1].split()
                if fields[0] == "Z": continue
                executable = os.readlink(path / "exe").removesuffix(" (deleted)")
            except (FileNotFoundError, PermissionError, ProcessLookupError):
                continue
            if any(executable.startswith(str(destination / slot) + "/")
                   for slot in ("runtime", "runtime.next", "runtime.rollback")) or (
                    previous.get("pgid") and int(fields[2]) == previous["pgid"]):
                live.append({"pid": int(path.name), "executable": executable})
        snapshots.append({"time": time.time(), "live": live})
        if live: raise RuntimeError(f"Owned runtime has not retired: {live}")
        time.sleep(1)
    (destination / "retirement.json").write_text(json.dumps(snapshots, indent=2) + "\n")


def install(source, destination):
    manifest = verify_runtime(source)
    runtime = destination / "runtime"
    if any((destination / slot).is_symlink()
           for slot in ("runtime", "runtime.next", "runtime.rollback")):
        raise ValueError("Refusing symbolic links in runtime slots")
    if runtime.exists() and (runtime / "eidos-runtime.json").read_bytes() == (source / "eidos-runtime.json").read_bytes():
        verify_runtime(runtime)
        return runtime
    retired(destination)
    successor, rollback = destination / "runtime.next", destination / "runtime.rollback"
    if successor.exists() or successor.is_symlink():
        raise ValueError("Preserve existing runtime.next until its ownership is reviewed")
    if runtime.exists(): verify_runtime(runtime)
    if rollback.exists(): verify_runtime(rollback)
    if shutil.disk_usage(destination).free < manifest["bytes"] + 1024**3:
        raise ValueError("Insufficient free space for runtime and 1 GiB headroom")
    shutil.copytree(source, successor)
    verify_runtime(successor)
    retired(destination)
    # Only a fully verified prior slot may be retired after its successor exists.
    if rollback.exists():
        verify_runtime(rollback)
        shutil.rmtree(rollback)
    if runtime.exists(): runtime.rename(rollback)
    try:
        successor.rename(runtime)
    except BaseException:
        if rollback.exists() and not runtime.exists(): rollback.rename(runtime)
        raise
    return runtime


def run(source, destination, port, wait):
    source, destination = source.resolve(), destination.resolve()
    if wait is not None and (port is None or not 1 <= wait <= 1800):
        raise ValueError("--wait needs a smoke DevTools port and a 1–1800 second bound")
    if port is not None:
        if not 1024 <= port <= 65535:
            raise ValueError("Choose an unprivileged local DevTools port")
        with socket.socket() as check:
            check.bind(("127.0.0.1", port))
    destination.mkdir(parents=True, exist_ok=True)
    with (destination / "runtime.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        runtime = install(source, destination)
        retired(destination)
        profile = destination / ("smoke-profile" if port is not None else "profile")
        environment = dict(os.environ, DISPLAY=":0", GDK_BACKEND="x11",
                           EIDOS_EXPERIMENT_PAGES=str(runtime / "pages"),
                           XDG_RUNTIME_DIR=f"/run/user/{os.getuid()}",
                           DBUS_SESSION_BUS_ADDRESS=f"unix:path=/run/user/{os.getuid()}/bus")
        command = [str(runtime / "chrome"), "--aven-desktop", "--ozone-platform=x11",
                   "--gtk-version=4", "--eidos-ui-library=" + str(runtime / "libEidosChromiumUI.so"),
                   "--user-data-dir=" + str(profile), "--no-first-run", "--no-default-browser-check",
                   "--enable-logging=stderr"]
        if port is not None:
            command += ["--remote-debugging-address=127.0.0.1", f"--remote-debugging-port={port}"]
        with (destination / "browser.log").open("w") as log:
            process = subprocess.Popen(command, env=environment, stdin=subprocess.DEVNULL,
                                       stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        receipt = {"pid": process.pid, "pgid": process.pid, "started": time.time(),
                   "command": command, "profile": str(profile), "devtools_port": port}
        (destination / "launch.json").write_text(json.dumps(receipt, indent=2) + "\n")
        print(json.dumps(receipt), flush=True)
        if wait is not None:
            try:
                process.wait(timeout=wait)
                receipt["timed_out"] = False
            except subprocess.TimeoutExpired:
                receipt["timed_out"] = True
                os.killpg(process.pid, signal.SIGTERM)
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait()
            except BaseException:
                receipt["interrupted"] = True
                if process.poll() is None:
                    os.killpg(process.pid, signal.SIGTERM)
                    try:
                        process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        os.killpg(process.pid, signal.SIGKILL)
                        process.wait()
                raise
            finally:
                receipt.update(exit_code=process.returncode, terminal=time.time())
                (destination / "exit.json").write_text(json.dumps(receipt, indent=2) + "\n")
            retired(destination)
            if process.returncode or receipt["timed_out"]:
                raise RuntimeError("Browser did not exit successfully; see exit.json")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--destination", type=Path, default=Path.home() / "eidos-browser")
    parser.add_argument("--devtools-port", type=int,
                        help="Enable loopback debugging in a separate smoke profile")
    parser.add_argument("--wait", type=int, metavar="SECONDS",
                        help="Supervise smoke execution and record its actual exit")
    args = parser.parse_args()
    run(args.source, args.destination, args.devtools_port, args.wait)
