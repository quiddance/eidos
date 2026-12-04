#!/usr/bin/env python3
"""Exercise one running Eidos browser through its own accessibility and X11 windows."""
import argparse
import ctypes as C
import json
import http.server
import threading
import os
from pathlib import Path
import re
import subprocess
import struct
import zlib
import time
import urllib.request


def wait(predicate, label, timeout=15):
    from gi.repository import GLib
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        while GLib.MainContext.default().pending():
            GLib.MainContext.default().iteration(False)
        try:
            value = predicate()
            if value:
                return value
        except Exception as error:
            last = error
        time.sleep(.03)
    raise AssertionError(f'Timed out: {label}; last error: {last}')


class Page:
    def __init__(self, endpoint, pages):
        import gi
        gi.require_version('Soup', '3.0')
        from gi.repository import Soup
        self.Soup = Soup
        self.endpoint, self.pages = endpoint, pages
        self.session, self.connection = Soup.Session(), None
        self.messages, self.serial = {}, 0

    def connect(self):
        targets = json.load(urllib.request.urlopen(self.endpoint + '/json', timeout=2))
        target = next(item for item in targets if item.get('type') == 'page' and item.get('url', '').startswith(self.pages))
        self.connection = None
        error = []
        def connected(session, result):
            try:
                self.connection = session.websocket_connect_finish(result)
                self.connection.connect('message', lambda connection, kind, data: self.messages.update({json.loads(data.get_data()).get('id'): json.loads(data.get_data())}))
            except Exception as failure:
                error.append(failure)
        self.session.websocket_connect_async(self.Soup.Message.new('GET', target['webSocketDebuggerUrl']), None, None, 0, None, connected)
        wait(lambda: self.connection or error, 'CDP connection')
        if error:
            raise error[0]
        return self

    def read(self, expression):
        self.serial += 1
        self.connection.send_text(json.dumps({'id': self.serial, 'method': 'Runtime.evaluate', 'params': {
            'expression': f"location.href.startsWith({json.dumps(self.pages)}) ? ({expression}) : null", 'returnByValue': True}}))
        response = wait(lambda: self.messages.pop(self.serial, None), 'CDP fixture assertion')
        if response.get('error') or response.get('result', {}).get('exceptionDetails'):
            raise AssertionError(response)
        return response['result']['result'].get('value')

    def close(self):
        if self.connection:
            self.connection.close(1000, 'finished')
            self.connection = None


class X11:
    class Key(C.Structure):
        _fields_ = [('type', C.c_int), ('serial', C.c_ulong), ('send_event', C.c_int),
                    ('display', C.c_void_p), ('window', C.c_ulong), ('root', C.c_ulong),
                    ('subwindow', C.c_ulong), ('time', C.c_ulong), ('x', C.c_int), ('y', C.c_int),
                    ('x_root', C.c_int), ('y_root', C.c_int), ('state', C.c_uint),
                    ('detail', C.c_uint), ('same_screen', C.c_int)]
    class Client(C.Structure):
        _fields_ = [('type', C.c_int), ('serial', C.c_ulong), ('send_event', C.c_int),
                    ('display', C.c_void_p), ('window', C.c_ulong), ('message_type', C.c_ulong),
                    ('format', C.c_int), ('data', C.c_long * 5)]
    class Event(C.Union):
        _fields_ = [('padding', C.c_long * 24)]

    def __init__(self, pid):
        self.lib = C.CDLL('libX11.so.6')
        signatures = {
            'XOpenDisplay': ([C.c_char_p], C.c_void_p),
            'XDefaultRootWindow': ([C.c_void_p], C.c_ulong),
            'XInternAtom': ([C.c_void_p, C.c_char_p, C.c_int], C.c_ulong),
            'XStringToKeysym': ([C.c_char_p], C.c_ulong),
            'XKeysymToKeycode': ([C.c_void_p, C.c_ulong], C.c_ubyte),
            'XSendEvent': ([C.c_void_p, C.c_ulong, C.c_int, C.c_long, C.c_void_p], C.c_int),
            'XFlush': ([C.c_void_p], C.c_int),
            'XSetInputFocus': ([C.c_void_p, C.c_ulong, C.c_int, C.c_ulong], C.c_int),
            'XResizeWindow': ([C.c_void_p, C.c_ulong, C.c_uint, C.c_uint], C.c_int),
            'XCloseDisplay': ([C.c_void_p], C.c_int),
            'XFree': ([C.c_void_p], C.c_int),
            'XGetWindowProperty': ([C.c_void_p, C.c_ulong, C.c_ulong, C.c_long, C.c_long, C.c_int, C.c_ulong, C.POINTER(C.c_ulong), C.POINTER(C.c_int), C.POINTER(C.c_ulong), C.POINTER(C.c_ulong), C.POINTER(C.c_void_p)], C.c_int),
            'XGetImage': ([C.c_void_p, C.c_ulong, C.c_int, C.c_int, C.c_uint, C.c_uint, C.c_ulong, C.c_int], C.c_void_p),
            'XGetPixel': ([C.c_void_p, C.c_int, C.c_int], C.c_ulong),
            'XDestroyImage': ([C.c_void_p], C.c_int),
        }
        for name, (arguments, result) in signatures.items():
            function = getattr(self.lib, name)
            function.argtypes, function.restype = arguments, result
        self.display = self.lib.XOpenDisplay(None)
        assert self.display, 'X11 display unavailable'
        self.root = self.lib.XDefaultRootWindow(self.display)
        listing = subprocess.check_output(['xwininfo', '-name', 'Eidos Browser'], text=True)
        self.top = int(re.search(r'Window id: (0x[0-9a-f]+)', listing).group(1), 16)
        actual, count, after = C.c_ulong(), C.c_ulong(), C.c_ulong()
        format, data = C.c_int(), C.c_void_p()
        assert self.lib.XGetWindowProperty(self.display, self.top, self.lib.XInternAtom(self.display, b'_NET_WM_PID', 0), 0, 1, False, 0, C.byref(actual), C.byref(format), C.byref(count), C.byref(after), C.byref(data)) == 0
        try:
            assert data and count.value == 1 and format.value == 32
            assert C.cast(data, C.POINTER(C.c_ulong))[0] == pid, 'Window belongs to another process'
        finally:
            if data:
                self.lib.XFree(data)

    def children(self):
        text = subprocess.check_output(['xwininfo', '-id', hex(self.top), '-children'], text=True)
        return [int(value, 16) for value in re.findall(r'^\s+(0x[0-9a-f]+)\s', text, re.M)]

    def size(self, window):
        text = subprocess.check_output(['xwininfo', '-id', hex(window)], text=True)
        return tuple(int(re.search(r'\b' + name + r':\s+(\d+)', text).group(1)) for name in ('Width', 'Height'))

    def send(self, window, value, mask):
        event = self.Event()
        C.memmove(C.byref(event), C.byref(value), C.sizeof(value))
        assert self.lib.XSendEvent(self.display, window, True, mask, C.byref(event))
        self.lib.XFlush(self.display)

    def click(self, window, x, y):
        self.lib.XSetInputFocus(self.display, window, 2, 0)
        for kind, mask in ((4, 4), (5, 8)):
            self.send(window, self.Key(type=kind, display=self.display, window=window, root=self.root,
                                      x=int(x), y=int(y), detail=1, same_screen=1), mask)

    def key(self, window, key):
        code = self.lib.XKeysymToKeycode(self.display, self.lib.XStringToKeysym(key.encode()))
        assert code, key
        for kind, mask in ((2, 1), (3, 2)):
            self.send(window, self.Key(type=kind, display=self.display, window=window, root=self.root,
                                      detail=code, same_screen=1), mask)

    def capture(self, window, path):
        listing = subprocess.check_output(['xwininfo', '-id', hex(window)], text=True)
        assert 'Map State: IsViewable' in listing, listing
        width, height = self.size(window)
        image = self.lib.XGetImage(self.display, window, 0, 0, width, height, C.c_ulong(-1), 2)
        assert image, 'Native window pixels unavailable'
        class Image(C.Structure):
            _fields_ = [(name, C.c_int) for name in ['width', 'height', 'xoffset', 'format']] + [('data', C.c_void_p)] + [(name, C.c_int) for name in ['byte_order', 'bitmap_unit', 'bitmap_bit_order', 'bitmap_pad', 'depth', 'bytes_per_line', 'bits_per_pixel']] + [(name, C.c_ulong) for name in ['red_mask', 'green_mask', 'blue_mask']]
        info = C.cast(image, C.POINTER(Image)).contents
        masks = [info.red_mask, info.green_mask, info.blue_mask]
        shifts = [(mask & -mask).bit_length() - 1 for mask in masks]
        pixels = bytearray()
        try:
            for y in range(height):
                pixels.append(0)
                for x in range(width):
                    pixel = self.lib.XGetPixel(image, x, y)
                    pixels.extend(((pixel & mask) >> shift) * 255 // (mask >> shift) for mask, shift in zip(masks, shifts))
        finally:
            self.lib.XDestroyImage(image)
        assert len(set(pixels)) > 8, 'Native capture is blank'
        def chunk(kind, data):
            return struct.pack('!I', len(data)) + kind + data + struct.pack('!I', zlib.crc32(kind + data))
        path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('!2I5B', width, height, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(pixels)) + chunk(b'IEND', b''))
        return {'xid': window, 'width': width, 'height': height, 'file': str(path)}

    def close_window(self):
        message = self.Client(type=33, display=self.display, window=self.top,
                              message_type=self.lib.XInternAtom(self.display, b'WM_PROTOCOLS', 0), format=32)
        message.data[0] = self.lib.XInternAtom(self.display, b'WM_DELETE_WINDOW', 0)
        self.send(self.top, message, 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--port', type=int, required=True)
    parser.add_argument('--pages', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    runtime = f'/run/user/{os.getuid()}'
    os.environ.update(DISPLAY=':0', XDG_RUNTIME_DIR=runtime,
                      DBUS_SESSION_BUS_ADDRESS=f'unix:path={runtime}/bus')
    # Only session connection settings are read; input always targets the verified app XID.
    environment = subprocess.check_output(['systemctl', '--user', 'show-environment'], text=True)
    for line in environment.splitlines():
        if line.startswith('XAUTHORITY='):
            os.environ['XAUTHORITY'] = line.split('=', 1)[1]
    import pyatspi
    desktop = pyatspi.Registry.getDesktop(0)
    def nodes(root):
        root.clearCache()
        yield root
        for child in root:
            if child:
                yield from nodes(child)
    app = wait(lambda: next((item for item in desktop if item.get_process_id() == args.pid and any(node.name == 'Go' and node.getRoleName() == 'button' for node in nodes(item))), None), 'owned GTK accessibility app')
    def find(name, role=None):
        return next((node for node in nodes(app) if node.name == name and (not role or node.getRoleName() == role)), None)
    def button(name):
        node = wait(lambda: find(name, 'button'), name)
        assert node.queryAction().doAction(0), name
    def navigate(url):
        address = wait(lambda: find('Address', 'text'), 'address field')
        assert address.queryEditableText().setTextContents(url)
        button('Go')
    endpoint = f'http://127.0.0.1:{args.port}'
    prefix = args.pages.resolve().as_uri() + '/'
    page, x11 = None, None
    result = {'pid': args.pid, 'passed': []}
    try:
        wait(lambda: find('Go', 'button'), 'native toolbar')
        x11 = X11(args.pid)
        child = wait(lambda: x11.children(), 'embedded Chromium X child')
        assert len(child) == 1, child
        child = child[0]
        assert min(x11.size(child)) > 100
        result['top_xid'], result['page_xid'] = x11.top, child
        result['passed'].append('single_attached_child')
        page = wait(lambda: Page(endpoint, prefix).connect(), 'fixture CDP target')
        wait(lambda: page.read('document.title') == 'Eidos Chromium One', 'initial page')
        rect = page.read("JSON.stringify(document.querySelector('input').getBoundingClientRect().toJSON())")
        rect = json.loads(rect)
        scale = page.read('devicePixelRatio')
        x11.click(child, (rect['x'] + 10) * scale, (rect['y'] + rect['height'] / 2) * scale)
        for character in 'nativeinput':
            x11.key(child, character)
        wait(lambda: page.read("document.querySelector('input').value") == 'nativeinput', 'native page keyboard input')
        result['passed'].append('native_keyboard')
        result['captures'] = [x11.capture(x11.top, args.out.with_suffix('.window.png')), x11.capture(child, args.out.with_suffix('.page.png'))]
        x11.key(child, 'Return')
        wait(lambda: page.read('document.title') == 'Eidos Chromium Two', 'native form submit')
        assert page.read('location.search').startswith('?name=nativeinput')
        result['passed'].append('native_form_submit')
        button('Back')
        wait(lambda: page.read('document.title') == 'Eidos Chromium One', 'history back')
        x11.click(child, 30, 30)
        x11.key(child, 'Next')
        wait(lambda: page.read('scrollY') > 0, 'native page scroll')
        result['passed'].append('native_scroll')
        button('Forward')
        wait(lambda: page.read('document.title') == 'Eidos Chromium Two', 'history forward')
        result['passed'].append('history')
        button('Reload')
        wait(lambda: page.read('document.readyState') == 'complete', 'reload')
        assert x11.children() == [child]
        before = x11.size(child)
        x11.lib.XResizeWindow(x11.display, x11.top, 1250, 900)
        x11.lib.XFlush(x11.display)
        wait(lambda: x11.size(child) != before, 'native resize')
        result['passed'].append('retained_resize')
        navigate('http://127.0.0.1:1/eidos-load-error')
        wait(lambda: any(node.name.startswith('Error:') for node in nodes(app)), 'load error status')
        result['passed'].append('load_error')
        navigate(prefix + 'first.html')
        wait(lambda: page.read('document.title') == 'Eidos Chromium One', 'recover from error')
        gate = threading.Event()
        class SlowPage(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                gate.wait(10)
                try:
                    self.send_response(200)
                    self.end_headers()
                    self.wfile.write(b'<title>Eidos slow fixture</title>')
                except (BrokenPipeError, ConnectionResetError):
                    pass
            def log_message(self, *arguments):
                pass
        with http.server.ThreadingHTTPServer(('127.0.0.1', 0), SlowPage) as server:
            worker = threading.Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                navigate(f'http://127.0.0.1:{server.server_port}/slow')
                wait(lambda: any(node.name.startswith('Loading ') for node in nodes(app)), 'loading status')
                button('Stop')
                wait(lambda: not any(node.name.startswith('Loading ') for node in nodes(app)), 'stop loading')
                result['passed'].append('stop_loading')
            finally:
                gate.set()
                server.shutdown()
                worker.join(2)
        navigate(prefix + 'first.html')
        wait(lambda: page.read('document.title') == 'Eidos Chromium One', 'recover after stop')
        button('Close / open tab')
        wait(lambda: not x11.children(), 'native child destroyed')
        wait(lambda: find('Tab closed'), 'closed status')
        page.close()
        button('Close / open tab')
        new_child = wait(lambda: x11.children(), 'replacement native child')
        assert len(new_child) == 1 and new_child[0] != child
        page = wait(lambda: Page(endpoint, prefix).connect(), 'replacement fixture')
        wait(lambda: page.read('document.title') == 'Eidos Chromium One', 'reopened page')
        result['passed'].append('close_reopen')
        page.close()
        x11.close_window()
        wait(lambda: not Path(f'/proc/{args.pid}').exists(), 'clean process retirement', 20)
        result['passed'].append('native_window_close')
        result['success'] = True
    except Exception as error:
        result['success'], result['error'] = False, str(error)
        raise
    finally:
        if page:
            page.close()
        if x11:
            x11.lib.XCloseDisplay(x11.display)
        args.out.write_text(json.dumps(result, indent=2) + '\n')
        print(json.dumps(result), flush=True)


if __name__ == '__main__':
    main()
