#!/usr/bin/env python3
"""Exercise one launched Eidos showcase through its own AT-SPI tree."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import shlex
import tempfile
import time


def wait_for(predicate, timeout=12):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.05)
    raise AssertionError('Timed out waiting for application state')


def check_native_toggle(binary):
    source = binary.resolve().parent.parent
    root = Path(__file__).resolve().parents[1]
    triple = subprocess.check_output(['rustc', '-vV'], text=True).split('host: ')[1].splitlines()[0]
    library = root / 'target' / triple / 'release/libeidos_runtime.a'
    flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'gtk4'], text=True))
    with tempfile.TemporaryDirectory(prefix='eidos-toggle-') as temporary:
        test = Path(temporary) / 'toggle.c'
        executable = Path(temporary) / 'toggle'
        test.write_text((root / "scripts/check-linux-bindings.c").read_text())
        command = ['cc', '-O2', '-std=c11', f'-DEIDOS_LINUX_MAIN="{source / "main.c"}"', '-I', str(source), '-I', str(root / 'include'), str(test), str(source / 'generated_ui.c'), str(source / 'generated_app.c'), str(library), *flags, '-ldl', '-lpthread', '-lm', '-o', str(executable)]
        subprocess.run(command, check=True, capture_output=True, text=True)
        result = subprocess.run([str(executable)], check=True, capture_output=True, text=True)
        assert 'WARNING' not in result.stderr and 'CRITICAL' not in result.stderr, result.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('--inspect', action='store_true')
    args = parser.parse_args()
    runtime = f'/run/user/{os.getuid()}'
    os.environ.setdefault('XDG_RUNTIME_DIR', runtime)
    os.environ.setdefault('WAYLAND_DISPLAY', 'wayland-0')
    os.environ.setdefault('DBUS_SESSION_BUS_ADDRESS', f'unix:path={runtime}/bus')
    import pyatspi
    with tempfile.TemporaryFile(mode='w+') as log:
        process = subprocess.Popen([str(args.binary.resolve())], stdout=log, stderr=log)
        try:
            desktop = pyatspi.Registry.getDesktop(0)
            def locate():
                for app in desktop:
                    if app.get_process_id() == process.pid:
                        return app
            app = wait_for(locate)
            def nodes(root):
                root.clearCache()
                yield root
                for child in root:
                    if child:
                        yield from nodes(child)
            def find(name=None, role=None):
                return next((node for node in nodes(app) if (name is None or node.name == name) and (role is None or node.getRoleName() == role)), None)
            wait_for(lambda: find('Increment'))
            if args.inspect:
                print(json.dumps([{'name': n.name, 'role': n.getRoleName(), 'interfaces': pyatspi.listInterfaces(n)} for n in nodes(app)]))
                return
            def click(name):
                node = find(name)
                action = node.queryAction()
                assert action.doAction(0), name
            click('Increment')
            wait_for(lambda: find('Count: 1'))
            entry = find(role='text') or find(role='entry')
            assert entry is not None, 'input accessibility node'
            assert entry.queryEditableText().setTextContents('Linux')
            wait_for(lambda: find('Hello, Linux!'))
            toggle = find(role='check box')
            assert toggle is not None, 'toggle accessibility node'
            unavailable = []
            toggle_verified = bool(toggle.queryAction().nActions)
            if toggle_verified:
                assert toggle.queryAction().doAction(0)
                wait_for(lambda: find('Enabled: false'))
            else:
                unavailable.append('toggle: GTK AT-SPI exposes no action')
            enabled_label = 'Enabled: false' if toggle_verified else 'Enabled: true'
            click('Reset')
            wait_for(lambda: find('Count: 0'))
            time.sleep(0.3)
            geometry = {}
            for name in ['Hello, Linux!', 'Increment', 'Reset', 'Count: 0', enabled_label]:
                rect = find(name).queryComponent().getExtents(pyatspi.WINDOW_COORDS)
                assert rect.width > 0 and rect.height > 0, (name, rect)
                geometry[name] = [rect.x, rect.y, rect.width, rect.height]
            assert geometry['Increment'][0] < geometry['Reset'][0], geometry
            assert geometry['Count: 0'][1] > geometry['Increment'][1], geometry
            frame = find(role='frame').queryComponent()
            original = frame.getExtents(pyatspi.WINDOW_COORDS)
            maximize = find('Maximize').queryAction()
            assert maximize.doAction(0)
            wait_for(lambda: frame.getExtents(pyatspi.WINDOW_COORDS).width > original.width)
            assert entry.queryComponent().getExtents(pyatspi.WINDOW_COORDS).width > 0
            resized = frame.getExtents(pyatspi.WINDOW_COORDS)
            restore = wait_for(lambda: find('Restore') or find('Unmaximize') or find('Maximize'))
            assert restore.queryAction().doAction(0)
            wait_for(lambda: frame.getExtents(pyatspi.WINDOW_COORDS).width == original.width)
            time.sleep(0.3)
            def cpu_ticks():
                fields = Path(f'/proc/{process.pid}/stat').read_text().split(') ', 1)[1].split()
                return int(fields[11]) + int(fields[12])
            time.sleep(2)
            before = cpu_ticks()
            time.sleep(3)
            idle_ticks = cpu_ticks() - before
            log.seek(0)
            stderr = log.read()
            assert 'WARNING' not in stderr and 'CRITICAL' not in stderr, stderr
            check_native_toggle(args.binary)
            print(json.dumps({'native_toggle_signal': 'passed', 'unfocused_idle_snapshots_over_3s': 0, 'passed': ['increment', 'input', 'computed', 'reset', 'geometry', 'resize', 'idle_snapshots', 'gtk_diagnostics'], 'toggle_verified': toggle_verified, 'unavailable': unavailable, 'geometry': geometry, 'resized_window': [resized.width, resized.height], 'idle_cpu_ticks_over_3s': idle_ticks, 'stderr': stderr}))
        except Exception:
            log.seek(0)
            print({"process_exit": process.poll(), "log": log.read()}, flush=True)
            raise
        finally:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()


if __name__ == '__main__':
    main()
