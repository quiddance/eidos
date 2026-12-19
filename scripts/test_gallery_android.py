import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import gallery_android as android
from gallery_devices import Device


class AndroidTests(unittest.TestCase):
    def test_device_states(self):
        with patch.object(android, '_run', return_value="""List of devices attached
one device product:blue model:Test_Phone transport_id:1
two offline transport_id:2
three unauthorized
four no permissions (user missing udev rules)
""") as run:
            one, two, three, four = android.devices()
        run.assert_called_once_with('devices', '-l')
        self.assertEqual(one, Device('one', 'Test Phone'))
        self.assertIn('offline', two.problem)
        self.assertIn('USB debugging', three.problem)
        self.assertIn('udev', four.problem)

    def test_missing_sdk_guidance_and_incompatible_device(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(android, '_sdk', return_value=Path(temp)), \
                patch.object(android.shutil, 'which', return_value=None), \
                patch.object(android.subprocess, 'run', side_effect=FileNotFoundError), \
                patch.object(android, '_run', side_effect=['25', 'x86_64']) as command:
            issues = '\n'.join(android.check(Path(temp), Device('serial', 'Device')))
        for term in ('platform-tools', 'JAVA_HOME', 'platforms;android', 'build-tools;', 'NDK', 'API 26', 'ARM64'):
            self.assertIn(term, issues)
        self.assertEqual(command.call_count, 2)
        for call in command.call_args_list:
            self.assertEqual(call.args[:2], ('-s', 'serial'))

    def test_stale_sdk_path_uses_local_sdk_for_build(self):
        with tempfile.TemporaryDirectory() as temp, patch.dict(os.environ, {
                'ANDROID_HOME': temp + '/missing', 'ANDROID_SDK_ROOT': temp}):
            with patch('sys.stderr'):
                self.assertEqual(android._sdk(), Path(temp))
            self.assertEqual(os.environ['ANDROID_HOME'], temp)

    @patch.object(android.build, 'metadata', return_value={'identifier': 'dev.custom.gallery'})
    @patch.object(android.build, 'android')
    @patch.object(android, '_adb', return_value='adb')
    @patch.object(android.subprocess, 'run')
    def test_install_and_launch_selected_device(self, run, adb, build, metadata):
        run.return_value = subprocess.CompletedProcess([], 0, 'Success', '')
        source = Path('source')
        android.deploy(source, Device('serial', 'Device'))
        build.assert_called_once_with(source)
        self.assertEqual([call.args[0] for call in run.call_args_list], [
            ['adb', '-s', 'serial', 'install', '-r', str(source / 'build/Eidos.apk')],
            ['adb', '-s', 'serial', 'shell', 'am', 'start', '-W', '-n', 'dev.custom.gallery/dev.eidos.EidosHost'],
        ])
        run.reset_mock()
        run.return_value = subprocess.CompletedProcess([], 0, 'Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE]', '')
        with self.assertRaisesRegex(ValueError, 'signing key'):
            android.deploy(source, Device('serial', 'Device'))
        self.assertEqual(run.call_count, 1)
        run.return_value = subprocess.CompletedProcess([], 0, '', 'Error type 3')
        with self.assertRaisesRegex(ValueError, 'Error type 3'):
            android._run('shell', 'am', 'start')


if __name__ == '__main__':
    unittest.main()
