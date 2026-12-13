#!/usr/bin/env python3
"""Build the GTK 4 surface driver locally or cross-compile for Linux ARM64."""

import os
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import rust


def arm64_flags():
    sdk = Path(os.environ["EIDOS_LINUX_SYSROOT"])
    llvm = Path(os.environ["EIDOS_LINUX_LLVM"])
    inc = sdk / "usr/include"
    lib = sdk / "usr/lib/aarch64-linux-gnu"
    glib = Path(os.environ.get("EIDOS_GLIB_ROOT", sdk / "usr"))
    glib_lib = glib / "lib/aarch64-linux-gnu"
    paths = [
        inc / name
        for name in (
            "gtk-4.0",
            "graphene-1.0",
            "pango-1.0",
            "cairo",
            "harfbuzz",
            "gdk-pixbuf-2.0",
            "freetype2",
            "pixman-1",
        )
    ]
    paths += [
        glib / "include/glib-2.0",
        glib_lib / "glib-2.0/include",
        lib / "graphene-1.0/include",
    ]
    return [
        llvm / "clang",
        "--target=aarch64-linux-gnu",
        f"--sysroot={sdk}",
        f"--gcc-toolchain={sdk}/usr",
        "-fuse-ld=lld",
        *[f"-I{p}" for p in paths],
    ], [
        f"-L{glib_lib}",
        "-lgtk-4",
        "-lpangocairo-1.0",
        "-lpango-1.0",
        "-lharfbuzz",
        "-lgdk_pixbuf-2.0",
        "-lcairo-gobject",
        "-lcairo",
        "-lgraphene-1.0",
        "-lgio-2.0",
        "-lgobject-2.0",
        "-lglib-2.0",
    ]


def main():
    output = ROOT / "build/surfaces/linux"
    output.mkdir(parents=True, exist_ok=True)
    if "EIDOS_LINUX_SYSROOT" in os.environ:
        target = "aarch64-unknown-linux-gnu"
        cc, libs = arm64_flags()
    else:
        target = next(
            line.split()[1]
            for line in subprocess.check_output(
                ["rustc", "-vV"], text=True
            ).splitlines()
            if line.startswith("host:")
        )
        cc = ["cc"]
        libs = shlex.split(
            subprocess.check_output(
                ["pkg-config", "--cflags", "--libs", "gtk4"], text=True
            )
        )
    with tempfile.TemporaryDirectory(dir=output) as work:
        source = Path(work) / "generated"
        subprocess.run(
            [
                "cargo",
                "run",
                "-q",
                "-p",
                "eidos-cli",
                "--",
                "build",
                HERE,
                "--target",
                "linux",
                "--out",
                source,
            ],
            cwd=ROOT,
            check=True,
        )
        library = rust(source, target)
        subprocess.run(
            [
                *cc,
                "-O2",
                "-Wall",
                "-Wextra",
                "-I",
                source,
                "-I",
                ROOT / "include",
                HERE / "linux.c",
                library,
                *libs,
                "-lm",
                "-lpthread",
                "-ldl",
                "-o",
                output / "SurfaceBench",
            ],
            check=True,
        )
    print(output / "SurfaceBench")


if __name__ == "__main__":
    main()
