import unittest
from unittest.mock import Mock, call, patch

import gallery_remote as remote
from gallery_devices import Device


class RemoteTests(unittest.TestCase):
    device = Device('core-id', 'Phone', udid='usb-id')

    def test_only_physical_apple_devices_need_iproxy(self):
        with patch.object(remote.shutil, 'which', return_value=None):
            for target in ('ios', 'ipados'):
                self.assertIn('brew install libusbmuxd', remote.check(target, self.device)[0])
            for target in ('ios-simulator', 'ipados-simulator', 'android'):
                self.assertEqual(remote.check(target, self.device), [])

    def test_apple_forwards_only_loopback_and_targets_usb_id(self):
        with patch.object(remote, 'local_port', return_value=42001), \
             patch.object(remote.subprocess, 'Popen') as popen:
            with remote.forward('ios', self.device, 41001) as port:
                self.assertEqual(port, 42001)
            popen.assert_called_once_with(['iproxy', '-u', 'usb-id', '-s', '127.0.0.1', '42001:41001'])
            popen.return_value.__enter__.return_value.terminate.assert_called_once()

    def test_android_releases_only_this_forward_on_interrupt(self):
        with patch.object(remote.gallery_android, '_run', return_value='41301') as adb:
            with self.assertRaises(KeyboardInterrupt), remote.forward('android', self.device, 41111) as port:
                self.assertEqual(port, 41301)
                raise KeyboardInterrupt()
            self.assertEqual(adb.call_args_list, [
                call('-s', 'core-id', 'forward', 'tcp:0', 'tcp:41111'),
                call('-s', 'core-id', 'forward', '--remove', 'tcp:41301'),
            ])

    def test_swap_validates_initial_tree_before_retiring_previous_app(self):
        session = remote.Session(None)
        old = Mock(path='old')
        old.save.return_value = b'selection'
        session.app = old
        bad, new = Mock(), Mock()
        bad.step.return_value = b''
        new.step.return_value = b'initial'
        with patch.object(remote, 'Catalog', side_effect=[bad, new]) as load:
            with self.assertRaises(ValueError):
                session.mount('bad')
            self.assertIs(session.app, old)
            bad.close.assert_called_once()
            old.close.assert_not_called()
            self.assertEqual(session.mount('new'), b'initial')
            load.assert_called_with('new', 2, b'selection')
            old.close.assert_called_once()
            self.assertIs(session.app, new)

    def test_reconnect_saves_before_recreating_same_catalog(self):
        session = remote.Session(None)
        old = Mock(path='same')
        session.app = old
        with patch.object(remote, 'Catalog') as load:
            session.mount('same')
            self.assertEqual(old.method_calls, [call.save(), call.close()])
            load.assert_called_once_with('same', 1, old.save.return_value)
