"""Drive a native Gallery receiver with a reloadable local Rust catalog."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import ctypes as c
import secrets
import shutil
import socket
import subprocess
import sys
import time

import gallery_android
import gallery_receiver
import gallery_transport


def check(target, device):
    issues = []
    if target in ('ios', 'ipados'):
        if not shutil.which('iproxy'):
            issues.append('Install iproxy with "brew install libusbmuxd" and connect the device '
                          'by USB. See https://formulae.brew.sh/formula/libusbmuxd')
        if device and not device.udid:
            issues.append('Missing device UDID. Connect by USB and pair with Xcode.')
    return issues


def local_port():
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        return sock.getsockname()[1]


@contextmanager
def forward(target, device, port):
    if target == 'android':
        adb = ('-s', device.id, 'forward')
        local = int(gallery_android._run(*adb, 'tcp:0', f'tcp:{port}'))
        try:
            yield local
        finally:
            try:
                gallery_android._run(*adb, '--remove', f'tcp:{local}')
            except ValueError as error:
                print(error, file=sys.stderr)
    elif target in ('ios', 'ipados'):
        local = local_port()
        with subprocess.Popen(['iproxy', '-u', device.udid, '-s', '127.0.0.1',
                               f'{local}:{port}']) as proxy:
            try:
                yield local
            finally:
                proxy.terminate()
    else:
        yield port


class Bytes(c.Structure):
    _fields_ = [('data', c.c_void_p), ('len', c.c_size_t)]

    @classmethod
    def view(cls, data):
        return cls(c.cast(c.c_char_p(data), c.c_void_p), len(data))

    def copy(self):
        if not self.len:
            return b''
        if not self.data:
            raise ValueError('Gallery could not render this preview. See the Rust diagnostic above.')
        return c.string_at(self.data, self.len)


class Catalog:
    def __init__(self, path, generation, state):
        self.path = path
        self.generation = generation
        self.lib = lib = c.CDLL(str(path))
        self.app = None
        try:
            lib.eidos_app_create.argtypes = []
            lib.eidos_app_create.restype = c.c_void_p
            lib.eidos_ui_destroy.argtypes = [c.c_void_p]
            lib.eidos_ui_destroy.restype = None
            lib.eidos_story_save_v1.argtypes = []
            lib.eidos_story_save_v1.restype = Bytes
            lib.eidos_story_restore_v1.argtypes = [Bytes]
            lib.eidos_story_restore_v1.restype = c.c_int
            lib.eidos_gallery_step_v1.argtypes = [c.c_void_p, c.c_uint64, Bytes]
            lib.eidos_gallery_step_v1.restype = Bytes
        except AttributeError as error:
            raise ValueError('Use an Eidos Gallery catalog with the remote feature.') from error
        if state and not lib.eidos_story_restore_v1(Bytes.view(state)):
            raise ValueError('Could not restore Gallery state')
        self.app = lib.eidos_app_create()
        if not self.app:
            raise ValueError('Could not create Gallery')

    def save(self):
        return self.lib.eidos_story_save_v1().copy()

    def step(self, events=b''):
        return self.lib.eidos_gallery_step_v1(self.app, self.generation, Bytes.view(events)).copy()

    def close(self):
        if self.app:
            self.lib.eidos_ui_destroy(self.app)
            self.app = None


class Session:
    def __init__(self, watcher):
        self.watcher = watcher
        self.app = None
        self.generation = 0
        self.path = None
        # Rust thread-local destructors can refer to retired library code.
        self.loaded = []

    def mount(self, path):
        self.generation += 1
        self.path = path
        state = self.app.save() if self.app else b''
        if self.app and self.app.path == path:
            # Reconnect to the same library. It owns one thread-local session.
            self.close()
        candidate = Catalog(path, self.generation, state)
        self.loaded.append(candidate.lib)
        try:
            initial = candidate.step()
            if not initial:
                raise ValueError('Gallery did not produce an initial view')
        except BaseException:
            candidate.close()
            raise
        self.close()
        self.app = candidate
        return initial

    def close(self):
        if self.app:
            self.app.close()
            self.app = None

    def drive(self, connection, worker):
        connection.send(self.mount(self.app.path if self.app else self.watcher.library()))
        print(f'Connected. Watching {self.watcher.manifest.parent} (Ctrl-C to stop)', flush=True)
        next_check = 0
        pending = None
        while True:
            events = connection.receive()
            update = self.app.step(events or b'')
            if update:
                connection.send(update)
            if pending and pending.done():
                pending.result()
                pending = None
                path = self.watcher.library()
                if path != self.path:
                    try:
                        initial = self.mount(path)
                    except (ValueError, OSError) as error:
                        print(f'{error} Keeping the previous preview.', file=sys.stderr)
                    else:
                        connection.send(initial)
            if not pending and time.monotonic() >= next_check:
                pending = worker.submit(self.watcher.poll)
                next_check = time.monotonic() + 0.2


def run(source, target, device, watcher):
    port, secret = local_port(), secrets.token_hex(32)
    print(f'Installing the Gallery receiver on {device.name}…', flush=True)
    gallery_receiver.install(source, target, device, port, secret)
    session = Session(watcher)
    with forward(target, device, port) as local, ThreadPoolExecutor(max_workers=1) as worker:
        deadline = time.monotonic() + 25
        try:
            while True:
                connected = False
                try:
                    with gallery_transport.connect(local, secret) as connection:
                        connected = True
                        session.drive(connection, worker)
                except OSError as error:
                    if connected:
                        print('Gallery disconnected. Waiting for the receiver…', flush=True)
                        deadline = time.monotonic() + 15
                    if time.monotonic() >= deadline:
                        raise ValueError(f'Cannot reach Gallery on {device.name}. Check the USB '
                                         f'connection and keep the app open. {error}') from error
                    time.sleep(0.25)
        finally:
            session.close()
