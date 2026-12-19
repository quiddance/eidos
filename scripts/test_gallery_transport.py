import hmac
import socket
import struct
import unittest
from unittest.mock import patch

import gallery_transport as transport


SECRET = 'a test key'
NONCE = bytes(range(32))
PEER = bytes(reversed(NONCE))


def proof(role):
    return hmac.digest(SECRET.encode(), role + NONCE + PEER, 'sha256')


def packet(direction, sequence, payload):
    body = struct.pack('<I', len(payload)) + payload
    message = direction + sequence.to_bytes(8, 'little') + body
    return body + hmac.digest(proof(b'session'), message, 'sha256')


class TransportTests(unittest.TestCase):
    def setUp(self):
        client, self.device = socket.socketpair()
        self.addCleanup(client.close)
        self.addCleanup(self.device.close)
        # A local socket pair has no TCP options. Only stub connection setup.
        for mock in (patch.object(socket.socket, 'setsockopt'),
                     patch('socket.create_connection', return_value=client),
                     patch('secrets.token_bytes', return_value=PEER)):
            mock.start()
            self.addCleanup(mock.stop)
        self.device.settimeout(1)
        self.device.sendall(b'EIDOGAL1' + NONCE + proof(b'device'))

    def test_exchange(self):
        with transport.connect(8080, SECRET) as conn, self.device.makefile('rb') as reader:
            self.assertEqual(reader.read(64), PEER + proof(b'host'))
            self.assertIsNone(conn.receive(timeout=0))
            for seq in range(2):
                conn.send(b'update data')
                expected = packet(b'update', seq, b'update data')
                self.assertEqual(reader.read(len(expected)), expected)
                self.device.sendall(packet(b'input', seq, b'input data'))
                self.assertEqual(conn.receive(), b'input data')

    def test_wrong_secret(self):
        with self.assertRaises(ConnectionError), transport.connect(8080, 'wrong'):
            self.fail('Handshake succeeded with wrong key')

    def test_tampered_tag(self):
        with transport.connect(8080, SECRET) as conn:
            data = bytearray(packet(b'input', 0, b'hello'))
            data[-1] ^= 1
            self.device.sendall(data)
            with self.assertRaises(ValueError):
                conn.receive()

    def test_replay(self):
        with transport.connect(8080, SECRET) as conn:
            self.device.sendall(packet(b'input', 0, b'hello') * 2)
            self.assertEqual(conn.receive(), b'hello')
            with self.assertRaises(ValueError):
                conn.receive()

    def test_oversized_length(self):
        with transport.connect(8080, SECRET) as conn:
            self.device.sendall(struct.pack('<I', 32 * 1024 * 1024 + 1))
            with self.assertRaises(ValueError):
                conn.receive()

    def test_truncated_packet(self):
        with transport.connect(8080, SECRET) as conn:
            self.device.sendall(b'\x01')
            self.device.shutdown(socket.SHUT_WR)
            with self.assertRaises(ConnectionError):
                conn.receive()


if __name__ == '__main__':
    unittest.main()
