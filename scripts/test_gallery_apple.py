import hashlib
import json
from pathlib import Path
import subprocess
import unittest
from unittest.mock import call, patch

import gallery_apple as apple
from gallery_devices import Device


@patch.object(apple.sys, 'platform', 'darwin')
class AppleDeviceTests(unittest.TestCase):
    def test_devices_use_json_and_filter_by_physical_family(self):
        def discover(*args, **kwargs):
            path = args[args.index('--json-output') + 1]
            rows = [
                dict(identifier='phone', hardwareProperties=dict(deviceType='iPhone', udid='udid'),
                     deviceProperties=dict(name='My phone', developerModeStatus='enabled'),
                     connectionProperties=dict(pairingState='paired', tunnelState='connected')),
                dict(identifier='pad', hardwareProperties=dict(deviceType='iPad'),
                     connectionProperties=dict(pairingState='paired', tunnelState='unavailable')),
                dict(identifier='sim', hardwareProperties=dict(deviceType='iPhone', reality='simulator')),
                dict(identifier='other', hardwareProperties=dict(deviceType='AppleWatch')),
            ]
            path.write_text(json.dumps(dict(result=dict(devices=rows))))
        with patch.object(apple.build, 'run', side_effect=discover):
            self.assertEqual(apple.devices('ios'), [Device('phone', 'My phone', '', 'udid')])
            tablet, = apple.devices('ipados')
            self.assertIn('Not connected', tablet.problem)

    def test_pairing_and_developer_mode(self):
        phone = dict(identifier='phone', hardwareProperties=dict(deviceType='iPhone'))
        self.assertIn('Not paired', apple._device(phone, 'ios').problem)
        phone.update(connectionProperties=dict(pairingState='paired', tunnelState='connected'),
                     deviceProperties=dict(developerModeStatus='disabled'))
        self.assertIn('Developer Mode', apple._device(phone, 'ios').problem)

    def test_missing_xcode_and_profile(self):
        with patch.object(apple.build, 'run', side_effect=FileNotFoundError):
            with self.assertRaisesRegex(ValueError, 'Xcode'):
                apple.devices('ios')
        with patch.object(apple.build, 'capture', side_effect=FileNotFoundError), \
             patch.object(apple.build, 'apple_settings', return_value={}):
            self.assertEqual(apple.check(Path('src'), None), [apple.XCODE, apple.SIGNING])

    def test_open_tunnel_on_demand_and_minimum_version(self):
        phone = dict(identifier='phone', hardwareProperties=dict(deviceType='iPhone'),
                     deviceProperties=dict(osVersionNumber='16.1', ddiServicesAvailable=False))
        for tunnel, transport in [('disconnected', 'wired'), ('connecting', 'localNetwork')]:
            phone.update(connectionProperties=dict(pairingState='paired', tunnelState=tunnel, transportType=transport))
            self.assertFalse(apple._device(phone, 'ios').problem)
        phone['deviceProperties']['osVersionNumber'] = '15.7'
        self.assertIn('16 or later', apple._device(phone, 'ios').problem)
        phone['connectionProperties']['tunnelState'] = 'unavailable'
        self.assertIn('Not connected', apple._device(phone, 'ios').problem)

    def test_ambiguous_identity_requires_fingerprint(self):
        fingerprint = hashlib.sha1(b'certificate').hexdigest().upper()
        profile = dict(ProvisionedDevices=['udid'], DeveloperCertificates=[b'certificate'])
        settings = dict(signing_identity='Apple Development', _profile=profile)
        identities = f'1) {fingerprint} "Apple Development: Example"\n2) {"F"*40} "Apple Development: Another"'
        with patch.object(apple.build, 'capture', return_value=identities), \
             patch.object(apple.build, 'apple_settings', return_value=settings):
            self.assertIn('Multiple', apple.check(Path('src'), None)[0])
            settings['signing_identity'] = fingerprint
            self.assertEqual(apple.check(Path('src'), None), [])

    def test_profile_must_include_the_device_and_certificate(self):
        fingerprint = hashlib.sha1(b'certificate').hexdigest().upper()
        profile = dict(ProvisionedDevices=['udid'], DeveloperCertificates=[b'certificate'])
        settings = dict(signing_identity='Apple Development', _profile=profile)
        with patch.object(apple.build, 'capture', return_value=f'1) {fingerprint} "Apple Development: Example"'), \
             patch.object(apple.build, 'apple_settings', return_value=settings):
            device = Device('phone', 'iPhone', '', 'udid')
            self.assertEqual(apple.check(Path('src'), device), [])
            profile.update(ProvisionedDevices=['another'], DeveloperCertificates=[b'other'])
            issues = apple.check(Path('src'), device)
            self.assertIn('UDID', issues[0])
            self.assertIn('certificate', issues[1])

    def test_install_then_launch_selected_identifier(self):
        src = Path('src')
        device = Device('phone', 'iPhone')
        with patch.object(apple.build, 'metadata', return_value=dict(target='ios', identifier='my.gallery')), \
             patch.object(apple.build, 'apple') as compile_app, patch.object(apple.build, 'run') as run:
            apple.deploy(src, device)
            compile_app.assert_called_once_with(src, 'ios')
            self.assertEqual(run.call_args_list, [
                call('xcrun', 'devicectl', 'device', 'install', 'app', '--device', 'phone', src / 'build/Eidos.app'),
                call('xcrun', 'devicectl', 'device', 'process', 'launch', '--device', 'phone',
                     '--terminate-existing', 'my.gallery'),
            ])
            run.reset_mock()
            run.side_effect = subprocess.CalledProcessError(1, 'devicectl')
            with self.assertRaisesRegex(ValueError, 'install'):
                apple.deploy(src, device)
            run.assert_called_once()


if __name__ == '__main__':
    unittest.main()
