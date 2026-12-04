#!/usr/bin/env python3
"""Prepare a two-translation-unit overlay without modifying Chromium's tree."""
import argparse
import hashlib
import json
from pathlib import Path
import shlex
import subprocess


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Expected one source anchor: {old[:100]!r}")
    return text.replace(old, new, 1)


def patch_desktop(text, adapter):
    text = replace_once(text, "namespace aven {", f'#include "{adapter}"\n\nnamespace aven {{')
    anchor = "    profile_alive_ = std::make_unique<ScopedProfileKeepAlive>(\n        profile, ProfileKeepAliveOrigin::kBrowserWindow);"
    text = replace_once(text, anchor, anchor + "\n    if (eidos_chromium::Start(profile, base::BindRepeating(\n            &DesktopParts::WindowClosed, weak_.GetWeakPtr()))) return;")
    return replace_once(text, "  void PostMainMessageLoopRun() override {", "  void PostMainMessageLoopRun() override {\n    eidos_chromium::Stop();")


def patch_x11(text):
    anchor = "namespace ui {"
    prefix = '''namespace {
thread_local uint32_t eidos_creation_parent = 0;
}
extern "C" __attribute__((visibility("default")))
uint32_t EidosX11SetCreationParent(uint32_t parent) {
  const uint32_t previous = eidos_creation_parent;
  eidos_creation_parent = parent;
  return previous;
}

'''
    text = replace_once(text, anchor, prefix + anchor)
    text = replace_once(text, "  override_redirect_ = req.override_redirect.has_value();", "  if (eidos_creation_parent) req.override_redirect = x11::Bool32(true);\n  override_redirect_ = req.override_redirect.has_value();")
    return replace_once(text, "  req.parent = x_root_window_;", "  req.parent = eidos_creation_parent\n      ? static_cast<x11::Window>(eidos_creation_parent) : x_root_window_;")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(source, output):
    source, output = source.resolve(), output.resolve()
    if output == source or source in output.parents:
        raise ValueError("Overlay must be outside the protected Chromium tree")
    output.mkdir(parents=True, exist_ok=True)
    here = Path(__file__).resolve().parent
    build = source / "out/aven-linux-arm64"
    ninja = source / "third_party/ninja/ninja"
    specs = [
        ("aven_desktop/desktop.cc", "obj/chrome/browser/core/desktop.o", patch_desktop),
        ("ui/ozone/platform/x11/x11_window.cc", "obj/ui/ozone/platform/x11/x11/x11_window.o", patch_x11),
    ]
    protected = [source / name for name, _, _ in specs]
    protected += [build / name for name in ("build.ninja", "toolchain.ninja", "obj/chrome/browser/core.ninja", "obj/chrome/chrome_initial.ninja", "obj/ui/ozone/ozone.ninja", "obj/ui/ozone/platform/x11/x11.ninja")]
    protected += [source / "third_party/llvm-build/Release+Asserts/bin/clang++", ninja]
    protected += [here / "engine_adapter.inc", here / "engine_api.h"]
    hashes = {str(path): sha(path) for path in protected}
    commands = []
    objects = {}
    for name, target, patch in specs:
        original = (source / name).read_text()
        patched = patch(original, here / "engine_adapter.inc") if patch == patch_desktop else patch(original)
        destination = output / Path(name).name
        destination.write_text(patched)
        hashes[str(destination)] = sha(destination)
        command = shlex.split(subprocess.check_output([str(ninja), "-C", str(build), "-t", "commands", "-s", target], text=True).strip())
        obj = output / Path(target).name
        command[command.index("-o") + 1] = str(obj)
        command[command.index("-MF") + 1] = str(obj) + ".d"
        command[command.index("-c") + 1] = str(destination)
        commands.append({"kind": "compile", "argv": command})
        objects[target] = str(obj)
    # Ninja expands response contents from the graph without creating rsp files.
    database = json.loads(subprocess.check_output([str(ninja), "-C", str(build), "-t", "compdb", "-x", "link", "solink"], text=True))
    for wanted in ("libui_ozone.so", "chrome"):
        matches = [entry for entry in database if entry["output"].removeprefix("./") == wanted]
        if len(matches) != 1:
            raise ValueError(f"Expected one link command for {wanted}, got {len(matches)}")
        command = shlex.split(matches[0]["command"])
        # Run the actual linker driver; wrappers only produce in-tree metadata.
        command = command[command.index("--") + 1:]
        if any(token.startswith("@") for token in command):
            graph = build / ("obj/ui/ozone/ozone.ninja" if wanted.endswith(".so")
                             else "obj/chrome/chrome_initial.ninja")
            lines = graph.read_text().splitlines()
            rule = "solink" if wanted.endswith(".so") else "link"
            edges = [i for i, line in enumerate(lines)
                     if line.startswith("build ") and f": {rule} " in line
                     and wanted in [token.removeprefix("./") for token in
                                    line.split(":", 1)[0].split()[1:]]]
            if len(edges) != 1:
                raise ValueError(f"Expected one response edge in {graph}")
            index = edges[0]
            inputs = lines[index].split(f": {rule} ", 1)[1].split(" |", 1)[0]
            variables = {}
            for line in lines[index + 1:]:
                if not line.startswith("  "): break
                key, value = line.strip().split(" = ", 1) if " = " in line else (line.strip().split(" =")[0], "")
                variables[key] = value
            response = inputs if rule == "link" else (
                "-Wl,--whole-archive " + inputs + " " + variables["solibs"] +
                " -Wl,--no-whole-archive " + variables["libs"])
            if "$" in response:
                raise ValueError("Unexpanded Ninja variable in link response")
            command = [argument for token in command for argument in
                       (shlex.split(response) if token.startswith("@") else [token])]
        command[command.index("-o") + 1] = str(output / wanted)
        command = [objects.get(token, token) for token in command]
        if wanted == "chrome":
            command = [str(output / "libui_ozone.so") if token in ("./libui_ozone.so", "libui_ozone.so") else token for token in command]
        commands.append({"kind": "link", "argv": command})
    plan = {"cwd": str(build), "protected_sha256": hashes, "commands": commands,
            "compiled": False, "surface_verified": False}
    (output / "plan.json").write_text(json.dumps(plan, indent=2) + "\n")
    assert all(sha(Path(path)) == digest for path, digest in hashes.items())
    print(json.dumps({"plan": str(output / "plan.json"), "compiles": 2, "links": 2, "compiled": False}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    prepare(args.source, args.output)
