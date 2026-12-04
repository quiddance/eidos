#!/usr/bin/env python3
"""Check one dynamic task app through its process-scoped AT-SPI tree."""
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
    raise AssertionError('Timed out waiting for task app state')


def native_check(binary):
    source = binary.resolve().parent.parent
    root = Path(__file__).resolve().parents[1]
    config = json.loads((source / 'eidos-build.json').read_text(encoding='utf-8'))
    triple = subprocess.check_output(['rustc', '-vV'], text=True).split('host: ')[1].splitlines()[0]
    target = Path(os.environ.get('CARGO_TARGET_DIR', root / 'target'))
    library = target / triple / 'release' / ('lib' + config['cargo_library'] + '.a')
    flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'gtk4'], text=True))
    with tempfile.TemporaryDirectory(prefix='eidos-native-tasks-') as directory:
        executable = Path(directory) / 'check'
        command = ['cc', '-O2', '-std=c11', f'-DEIDOS_LINUX_MAIN="{source / "main.c"}"', '-I', str(source), '-I', str(root / 'include'), str(root / 'scripts/check-linux-tasks-native.c'), str(library), *flags, '-ldl', '-lpthread', '-lm', '-o', str(executable)]
        subprocess.run(command, check=True, capture_output=True, text=True)
        result = subprocess.run([str(executable)], capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr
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
            app = wait_for(lambda: next((app for app in desktop if app.get_process_id() == process.pid), None))
            def nodes(root):
                root.clearCache()
                yield root
                for child in root:
                    if child:
                        yield from nodes(child)
            def find(name, role=None):
                return next((node for node in nodes(app) if node.name == name and (role is None or node.getRoleName() == role)), None)
            def titles():
                return [node for node in nodes(app) if node.name == 'Task title' and node.getRoleName() == 'text']
            def content(node):
                return node.queryText().getText(0, -1)
            def click(name):
                assert find(name, 'button').queryAction().doAction(0)
            wait_for(lambda: find('Add task', 'button'))
            if args.inspect:
                print(json.dumps([{'name': n.name, 'role': n.getRoleName()} for n in nodes(app)]))
                return
            first = wait_for(lambda: titles())[0]
            assert first.queryEditableText().setTextContents('Plan revised on Linux')
            wait_for(lambda: content(first) == 'Plan revised on Linux')
            before_y = first.queryComponent().getExtents(pyatspi.WINDOW_COORDS).y
            click('Reverse order')
            wait_for(lambda: first.queryComponent().getExtents(pyatspi.WINDOW_COORDS).y > before_y)
            assert content(first) == 'Plan revised on Linux'
            draft = find('New task', 'text')
            assert draft.queryEditableText().setTextContents('Linux dynamic task')
            click('Add task')
            wait_for(lambda: find('4 remaining'))
            assert content(draft) == ''
            search = find('Filter tasks', 'text')
            assert search.queryEditableText().setTextContents('Linux dynamic')
            wait_for(lambda: len(titles()) == 1)
            assert content(titles()[0]) == 'Linux dynamic task'
            assert search.queryEditableText().setTextContents('no-match-here')
            wait_for(lambda: find('No tasks match your filter.'))
            assert not titles()
            assert search.queryEditableText().setTextContents('')
            wait_for(lambda: len(titles()) == 4)
            click('Delete')
            wait_for(lambda: find('3 remaining'))
            assert len(titles()) == 3
            frame = find('Eidos Tasks', 'frame').queryComponent()
            original = frame.getExtents(pyatspi.WINDOW_COORDS)
            click('Maximize')
            wait_for(lambda: frame.getExtents(pyatspi.WINDOW_COORDS).width > original.width)
            restore = wait_for(lambda: find('Restore', 'button') or find('Unmaximize', 'button') or find('Maximize', 'button'))
            assert restore.queryAction().doAction(0)
            wait_for(lambda: frame.getExtents(pyatspi.WINDOW_COORDS).width == original.width)
            time.sleep(0.3)
            log.seek(0)
            diagnostics = log.read()
            assert 'WARNING' not in diagnostics and 'CRITICAL' not in diagnostics, diagnostics
            native_check(args.binary)
            print(json.dumps({'native_passed': ['toggle', 'clear_completed', 'retained_widget', '30_insertions', 'scroll', 'zero_idle_snapshots_over_3s'], 'passed': ['edit', 'retained_native_row_after_reorder', 'add', 'filter', 'empty_branch', 'delete', 'resize', 'gtk_diagnostics'], 'pid': process.pid, 'stderr': diagnostics}))
        except Exception:
            log.seek(0)
            print(json.dumps({'process_exit': process.poll(), 'stderr': log.read()}), flush=True)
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
