#!/usr/bin/env python3
"""Install or remove the exact Eidos executable's Ubuntu userns profile."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess


def configure(remove=False):
    if os.geteuid() != 0:
        raise PermissionError("Run this installation step as root")
    source = Path(__file__).with_name("eidos-browser.apparmor")
    data = source.read_bytes()
    target = Path("/etc/apparmor.d/eidos-chromium")
    digest = hashlib.sha256(data).hexdigest()
    if remove:
        if target.is_symlink() or target.read_bytes() != data:
            raise ValueError("Refusing to remove a changed or unknown profile")
        subprocess.run(["apparmor_parser", "-R", str(target)], check=True)
        target.unlink()
    else:
        fd = os.open(target, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644)
        with os.fdopen(fd, "wb") as stream:
            os.fchmod(stream.fileno(), 0o644)
            os.fchown(stream.fileno(), 0, 0)
            stream.write(data)
        assert target.read_bytes() == data
        assert target.stat().st_uid == 0 and target.stat().st_gid == 0
        assert target.stat().st_mode & 0o777 == 0o644
        subprocess.run(["apparmor_parser", "-r", str(target)], check=True)
    print(json.dumps({"profile": str(target), "sha256": digest, "removed": remove}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--remove", action="store_true")
    configure(parser.parse_args().remove)
