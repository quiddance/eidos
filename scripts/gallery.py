"""Run Eidos Gallery locally or on a selected mobile device."""
import argparse
import filecmp
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

if sys.version_info < (3, 9):
    sys.exit("Gallery requires Python 3.9 or newer. Install it from https://www.python.org/downloads/.")

import build
import gallery_android
import gallery_apple
import gallery_devices
import gallery_simulator
import story_loader

DESKTOP = {"darwin": "macos", "linux": "linux", "win32": "windows"}
SUFFIX = {"macos": ".dylib", "linux": ".so", "windows": ".dll"}


def watch_paths(manifest):
    """Follow local dependency paths, including SDKs outside the workspace."""
    pending = [manifest]
    known, roots, files, visited = {}, set(), set(), set()
    while pending:
        path = pending.pop().resolve()
        if path in visited:
            continue
        visited.add(path)
        if path not in known:
            meta = json.loads(subprocess.check_output([
                "cargo", "metadata", "--format-version", "1", "--no-deps",
                "--manifest-path", path,
            ]))
            known.update((Path(p["manifest_path"]).resolve(), p) for p in meta["packages"])
            workspace = Path(meta["workspace_root"])
            files.add(workspace / "Cargo.lock")
            files.add(workspace / "Cargo.toml")
        package = known[path]
        files.add(path)
        for target in package["targets"]:
            source = Path(target["src_path"])
            if "custom-build" in target["kind"]:
                files.add(source)
            elif {"lib", "staticlib", "rlib", "cdylib", "proc-macro"}.intersection(target["kind"]):
                roots.add(source.parent)
        for dep in package["dependencies"]:
            if dep.get("path") and dep.get("kind") != "dev":
                pending.append(Path(dep["path"]) / "Cargo.toml")
    return roots, files


def snapshot(paths):
    roots, files = paths
    paths = files.copy()
    for root in roots:
        for directory, children, names in os.walk(root):
            children[:] = [name for name in children if name not in (".git", "target")]
            paths.update(Path(directory) / name for name in names if name.endswith(".rs"))
    result = {}
    for path in paths:
        try:
            stat = path.stat()
            result[path] = (stat.st_mtime_ns, stat.st_size, stat.st_ino)
        except FileNotFoundError:
            pass  # Editors commonly save via rename.
    return result


def compile_library(manifest, directory, platform, generation, *, remote=False):
    # Request cdylib even for applications that normally declare only staticlib.
    result = subprocess.run([
        "cargo", "rustc", "--manifest-path", manifest, "--lib", "--crate-type", "cdylib",
        "--features", "eidos-story/remote" if remote else "eidos-story/reload", "--message-format", "json-render-diagnostics",
    ], stdout=subprocess.PIPE, env=dict(os.environ, CARGO_INCREMENTAL="1", CARGO_PROFILE_DEV_DEBUG="0"))
    if result.returncode:
        return False
    suffix = SUFFIX[platform]
    for line in result.stdout.splitlines():
        message = json.loads(line)
        if (message.get("reason") != "compiler-artifact"
                or Path(message["manifest_path"]).resolve() != manifest):
            continue
        for filename in message["filenames"]:
            if filename.endswith(suffix):
                current = directory / "current"
                if current.exists():
                    last = directory / f"story-{current.read_text(encoding='ascii')}{suffix}"
                    if filecmp.cmp(filename, last, shallow=False):
                        return True
                shutil.copyfile(filename, directory / f"story-{generation}{suffix}")
                marker = directory / "next"
                marker.write_text(str(generation), encoding="ascii")
                marker.replace(current)
                print(f"Gallery build {generation} ready", flush=True)
                return True
    raise ValueError("Cargo did not emit a Gallery dynamic library")


def shell(source, platform):
    story_loader.generate(source)
    if platform == "macos":
        build.apple(source, platform, watch=True)
        return source / "build/Eidos.app/Contents/MacOS/Eidos"
    if platform == "linux":
        build.linux(source, watch=True)
        return source / "build/eidos"
    build.windows(source, watch=True)
    return source / "build/Eidos.exe"


class Watcher:
    def __init__(self, manifest, directory, platform, *, remote=False):
        self.manifest = manifest
        self.directory = directory
        self.platform = platform
        self.remote = remote
        self.paths = watch_paths(manifest)
        self.previous = snapshot(self.paths)
        self.generation = 0
        if not self.build():
            raise ValueError("initial build failed")
        # Cargo can create or refresh lockfiles during the first build.
        for path, stamp in snapshot(self.paths).items():
            if path.name == "Cargo.lock":
                self.previous[path] = stamp

    def build(self):
        self.generation += 1
        return compile_library(self.manifest, self.directory, self.platform, self.generation, remote=self.remote)

    def library(self):
        current = (self.directory / 'current').read_text(encoding='ascii')
        return self.directory / f'story-{current}{SUFFIX[self.platform]}'

    def poll(self):
        if snapshot(self.paths) == self.previous:
            return
        time.sleep(0.12)
        # Record before building so an edit during compilation gets a second pass.
        self.previous = snapshot(self.paths)
        if not self.build():
            print("Build failed. Keeping the previous preview.", file=sys.stderr, flush=True)
            return
        try:
            self.paths = watch_paths(self.manifest)
        except subprocess.CalledProcessError:
            pass  # Another edit may have started during compilation.


def watch(manifest, directory, platform, executable, env):
    watcher = Watcher(manifest, directory, platform)
    process = subprocess.Popen([executable], env=env)
    print(f"Watching {manifest.parent} (PID {process.pid})", flush=True)
    try:
        while process.poll() is None:
            time.sleep(0.2)
            watcher.poll()
        return process.returncode
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait()


RUNNERS = {
    'android': gallery_android,
    'ios': gallery_apple,
    'ipados': gallery_apple,
    'ios-simulator': gallery_simulator,
    'ipados-simulator': gallery_simulator,
}


def devices(target):
    if target == 'android':
        return gallery_android.devices()
    return RUNNERS[target].devices(target)


def list_devices(target):
    targets = RUNNERS if sys.platform == 'darwin' else ['android']
    succeeded = False
    for name in ([target] if target else targets):
        try:
            rows = devices(name)
            print(f'{name}\n{gallery_devices.listing(rows) or "  No devices detected."}')
            succeeded = True
        except ValueError as error:
            print(f'{name}: {error}', file=sys.stderr)
    return 0 if succeeded else 1


def rust_check(target):
    if not shutil.which('cargo') or not shutil.which('rustc'):
        raise ValueError('Install Rust with https://rustup.rs/ and add Cargo and rustc to PATH.')
    if not target:
        return []
    triple = ('aarch64-linux-android' if target == 'android' else
              'aarch64-apple-ios-sim' if target.endswith('-simulator') else 'aarch64-apple-ios')
    try:
        libraries = Path(build.capture('rustc', '--print', 'target-libdir', '--target', triple))
        if any(libraries.glob('libstd-*.rlib')):
            return []
    except (OSError, subprocess.SubprocessError):
        pass
    return [f'Install the Rust target for {target} with "rustup target add {triple}".']


def prepare_apple(source, args):
    # Only adjust the temporary build. Keep profiles and local identities out of Cargo.toml.
    config = build.metadata(source)
    settings = config.setdefault('apple', {})
    if args.target.endswith('-simulator'):
        settings.pop('signing_identity', None)
        settings.pop('provisioning_profile', None)
    if args.profile:
        if not args.profile.expanduser().is_file():
            raise ValueError(f'No provisioning profile at {args.profile}. {gallery_apple.SIGNING}')
        dest = source / 'Gallery.mobileprovision'
        shutil.copyfile(args.profile.expanduser(), dest)
        settings['provisioning_profile'] = dest.name
    if args.signing_identity:
        settings['signing_identity'] = args.signing_identity
    if args.bundle_id:
        if len(args.bundle_id) > 128 or not re.fullmatch(r'[A-Za-z][A-Za-z0-9]{0,62}(?:\.[A-Za-z][A-Za-z0-9]{0,62})+', args.bundle_id):
            raise ValueError('Use a reverse-DNS bundle ID such as com.example.gallery.')
        config['identifier'] = args.bundle_id
    (source / 'eidos-build.json').write_text(json.dumps(config), encoding='utf-8')


def run_mobile(source, args, problems, manifest=None):
    target = args.target
    runner = RUNNERS[target]
    if target != 'android':
        prepare_apple(source, args)
    device = None
    try:
        device = gallery_devices.select(devices(target), args.device, target)
        print(f'Selected {device.name} ({device.id})', flush=True)
    except ValueError as error:
        problems.append(str(error))
    problems.extend(runner.check(source, device))
    if args.watch:
        import gallery_remote
        problems.extend(gallery_remote.check(target, device))
    if problems:
        print(f'Gallery setup for {target} needs attention:', file=sys.stderr)
        for issue in dict.fromkeys(problems):
            print(f'  - {issue}', file=sys.stderr)
        if not args.doctor:
            print('Repeat this command with --doctor to check setup without deploying.', file=sys.stderr)
        return 1
    if args.doctor:
        print(f'Ready to build and run Gallery on {device.name}.')
        return 0
    if args.watch:
        if args.tokens:
            os.environ['EIDOS_STORY_TOKENS'] = str(args.tokens.resolve(strict=True))
            os.environ['EIDOS_STORY_MODE'] = args.mode or ''
        os.environ['EIDOS_PREVIEW_PLATFORM'] = 'android' if target == 'android' else 'ios'
        watcher = Watcher(manifest, source.parent, DESKTOP[sys.platform], remote=True)
        return gallery_remote.run(source, target, device, watcher)
    print(f'Building {build.metadata(source)["identifier"]} for {target}…', flush=True)
    runner.deploy(source, device)
    print(f'Launched Gallery on {device.name}.')
    return 0


def parse_args(argv=None):
    parser = argparse.ArgumentParser(prog='eidos gallery', description=__doc__, allow_abbrev=False)
    parser.add_argument('cli', type=Path, help=argparse.SUPPRESS)
    parser.add_argument('path', nargs='?', type=Path, help='Gallery package or Cargo.toml (default: current package or bundled Gallery at the checkout root)')
    parser.add_argument('--target', choices=RUNNERS, help='Build, install and launch on a mobile target')
    parser.add_argument('--device', help='Exact device ID or unique name from --list-devices')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--list-devices', action='store_true', help='List device IDs and availability without building')
    mode.add_argument('--doctor', action='store_true', help='Check mobile build tools, signing and connectivity without installing')
    parser.add_argument('--watch', action='store_true', help='Watch Rust sources on this computer and preview edits in place (default on desktop)')
    parser.add_argument('--tokens', type=Path, help='Watch a token file with live reload')
    parser.add_argument('--mode', help='Figma mode for --tokens')
    parser.add_argument('--profile', type=Path, help='Local iOS development provisioning profile')
    parser.add_argument('--signing-identity', help='Apple signing certificate name or SHA-1 fingerprint')
    parser.add_argument('--bundle-id', help='Apple bundle ID for this build')
    args = parser.parse_intermixed_args(argv)
    if args.device is not None and not args.device.strip():
        parser.error('--device requires a nonempty device ID or name')
    if args.list_devices and (args.watch or args.device or args.tokens or args.mode or args.profile or args.signing_identity or args.bundle_id):
        parser.error('--list-devices accepts only an optional --target')
    if not args.target and (args.doctor or args.device or args.bundle_id):
        parser.error('choose a mobile platform with --target')
    if args.target and args.tokens and not args.watch:
        parser.error('use --watch to preview a token file on a device')
    if args.mode and not args.tokens:
        parser.error('--mode requires --tokens')
    if args.target not in ('ios', 'ipados') and (args.signing_identity or args.profile):
        parser.error('--profile and --signing-identity are for physical iPhones and iPads')
    if args.target == 'android' and args.bundle_id:
        parser.error('--bundle-id is for Apple targets. Set the Android identifier in Cargo.toml')
    return args


def main():
    args = parse_args()
    if args.list_devices:
        return list_devices(args.target)
    problems = rust_check(args.target)
    platform = args.target or DESKTOP.get(sys.platform)
    if not platform:
        raise ValueError('Desktop watch runs on macOS, Linux and Windows.')
    path = args.path or (build.ROOT / 'examples/rust-gallery' if Path.cwd() == build.ROOT else Path.cwd())
    manifest = (path / 'Cargo.toml' if path.is_dir() else path).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix='eidos-gallery-') as session:
        directory = Path(session).resolve()
        source = directory / 'host'
        build.run(args.cli, 'build', manifest, '--target', platform.removesuffix('-simulator'), '--out', source)
        if build.native_config(source).get('entry') == 'external':
            raise ValueError('Gallery requires a standalone application package.')
        if args.target:
            return run_mobile(source, args, problems, manifest)
        env = dict(os.environ, EIDOS_STORY_DIR=str(directory))
        if args.tokens:
            env['EIDOS_STORY_TOKENS'] = str(args.tokens.resolve(strict=True))
            env['EIDOS_STORY_MODE'] = args.mode or ''
        return watch(manifest, directory, platform, shell(source, platform), env)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f'Gallery: {error}')
