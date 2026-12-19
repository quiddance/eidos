"""Authenticated loopback connection to a USB-forwarded Gallery receiver."""
from __future__ import annotations

from contextlib import contextmanager
import hmac
import secrets
import select
import socket
import struct
from typing import Iterator

# Keep framing in sync with eidos-gallery-link/src/{transport,wire}.rs.
LIMIT = 32 * 1024 * 1024
MAGIC = b'EIDOGAL1'


def _read(stream: socket.socket, size: int) -> bytes:
    data = bytearray()
    while len(data) < size:
        chunk = stream.recv(size - len(data))
        if not chunk:
            raise ConnectionError('Gallery receiver disconnected')
        data.extend(chunk)
    return bytes(data)


def _tag(key: bytes, direction: bytes, sequence: int, payload: bytes) -> bytes:
    mac = hmac.new(key, direction, 'sha256')
    mac.update(struct.pack('<QI', sequence, len(payload)))
    mac.update(payload)
    return mac.digest()


class Connection:
    def __init__(self, stream: socket.socket, key: bytes):
        self._stream = stream
        self._key = key
        self._sent = self._received = 0

    def send(self, payload: bytes) -> None:
        if len(payload) > LIMIT:
            raise ValueError('Gallery update exceeds packet limit')
        tag = _tag(self._key, b'update', self._sent, payload)
        self._stream.sendall(struct.pack('<I', len(payload)) + payload + tag)
        self._sent += 1

    def receive(self, timeout: float = 0.03) -> bytes | None:
        if not select.select([self._stream], [], [], timeout)[0]:
            return None
        size, = struct.unpack('<I', _read(self._stream, 4))
        if size > LIMIT:
            raise ValueError('Gallery input exceeds packet limit')
        payload = _read(self._stream, size)
        expected = _tag(self._key, b'input', self._received, payload)
        if not hmac.compare_digest(_read(self._stream, 32), expected):
            raise ValueError('Invalid Gallery input authentication tag')
        self._received += 1
        return payload


@contextmanager
def connect(port: int, secret: str) -> Iterator[Connection]:
    with socket.create_connection(('127.0.0.1', port), timeout=3) as stream:
        stream.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        if _read(stream, len(MAGIC)) != MAGIC:
            raise ConnectionError('Invalid Gallery receiver handshake')
        nonce = _read(stream, 32)
        peer = secrets.token_bytes(32)

        def proof(role: bytes) -> bytes:
            return hmac.digest(secret.encode(), role + nonce + peer, 'sha256')

        stream.sendall(peer + proof(b'host'))
        if not hmac.compare_digest(_read(stream, 32), proof(b'device')):
            raise ConnectionError('Gallery receiver authentication failed')
        yield Connection(stream, proof(b'session'))
