#!/usr/bin/env python3
"""Install a direct user launcher and optional desktop entry after runtime setup."""
import argparse
import os
from pathlib import Path
import shlex

from run_guest import verify_runtime


def guarded_write(path, contents, mode):
    data = contents.encode()
    if path.is_symlink():
        raise ValueError(f"Refusing symbolic link: {path}")
    if path.exists():
        if not path.is_file() or path.stat().st_uid != os.getuid() or path.read_bytes() != data:
            raise ValueError(f"Preserve existing unknown file: {path}")
        if path.stat().st_mode & 0o777 != mode:
            raise ValueError(f"Preserve existing file permissions: {path}")
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, mode)
    with os.fdopen(fd, "wb") as stream:
        os.fchmod(stream.fileno(), mode)
        stream.write(data)


def install(destination, desktop=None):
    destination = destination.resolve()
    manifest = verify_runtime(destination / "runtime")
    if not {"pages/first.html", "pages/second.html"} <= manifest["files"].keys():
        raise ValueError("Install the runtime's bundled example pages before its launcher")
    launcher = destination / "launch"
    script = f'''#!/bin/sh
set -eu
root={shlex.quote(str(destination))}
export GDK_BACKEND=x11
export EIDOS_EXPERIMENT_PAGES="$root/runtime/pages"
export DISPLAY="${{DISPLAY:-:0}}"
export XDG_RUNTIME_DIR="${{XDG_RUNTIME_DIR:-/run/user/$(id -u)}}"
export DBUS_SESSION_BUS_ADDRESS="${{DBUS_SESSION_BUS_ADDRESS:-unix:path=$XDG_RUNTIME_DIR/bus}}"
exec "$root/runtime/chrome" --aven-desktop --ozone-platform=x11 --gtk-version=4 \\
  "--eidos-ui-library=$root/runtime/libEidosChromiumUI.so" \\
  "--user-data-dir=$root/profile" --no-first-run --no-default-browser-check
'''
    guarded_write(launcher, script, 0o755)
    if desktop is not None:
        escaped = str(launcher)
        if "\n" in escaped or "\r" in escaped:
            raise ValueError("Unsupported newline in desktop executable path")
        for character in ("\\", '"', "`", "$"):
            escaped = escaped.replace(character, "\\" + character)
        entry = f'''[Desktop Entry]
Type=Application
Name=Eidos Browser
Comment=Browse with Chromium and Eidos native controls
Exec="{escaped}"
Icon=web-browser
Terminal=false
StartupNotify=true
Categories=Network;WebBrowser;
'''
        guarded_write(desktop, entry, 0o644)
    print(launcher)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--destination", type=Path, default=Path.home() / "eidos-browser")
    parser.add_argument("--desktop", action="store_true", help="Add Eidos Browser to the application menu")
    args = parser.parse_args()
    install(args.destination, Path.home() / ".local/share/applications/eidos-browser.desktop"
            if args.desktop else None)
