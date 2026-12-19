"""Build, install and launch a Gallery on a paired iPhone or iPad."""
import hashlib
import json
from pathlib import Path
import plistlib
import re
import subprocess
import sys
import tempfile
from typing import Optional

import build
from gallery_devices import Device


XCODE = ("Install full Xcode with iOS support on macOS. Open it to finish setup, then "
         "select it under Xcode > Settings > Locations > Command Line Tools. "
         "Check 'xcrun --find devicectl' and 'xcrun --sdk iphoneos --show-sdk-path'.")
PAIR = ("Connect and unlock the device, trust this Mac, then pair it in Xcode > "
        "Window > Devices and Simulators. Enable Developer Mode under Settings > "
        "Privacy & Security on the device and restart it if prompted.")
SIGNING = ("In Xcode, sign in to your Apple account and select your development team. "
           "Use 'security find-identity -v -p codesigning' to find an Apple Development identity. "
           "Pass --signing-identity NAME --profile PATH and, if needed, --bundle-id ID, "
           "or configure [package.metadata.eidos.apple]. The issued profile must include this device. "
           "https://developer.apple.com/help/account/provisioning-profiles/create-a-development-provisioning-profile/")


def _device(record: dict, target: str) -> Optional[Device]:
    hardware = record.get('hardwareProperties', {})
    kind = 'iPad' if target == 'ipados' else 'iPhone'
    if hardware.get('deviceType', '').lower() != kind.lower() or hardware.get('reality', 'physical') != 'physical':
        return None
    props = record.get('deviceProperties', {})
    connection = record.get('connectionProperties', {})
    udid = hardware.get('udid', '')
    identifier = record.get('identifier') or udid
    if not identifier:
        return None
    problem = ''
    tunnel = connection.get('tunnelState')
    reachable = tunnel == 'connected' or (
        tunnel in ('disconnected', 'connecting') and
        connection.get('transportType') in ('usb', 'wired', 'network', 'localNetwork', 'wifi')
    )
    version = re.match(r'\d+', props.get('osVersionNumber') or '')
    if connection.get('pairingState') != 'paired':
        problem = 'Not paired. ' + PAIR
    elif not reachable:
        problem = 'Not connected to CoreDevice. ' + PAIR
    elif version and int(version.group()) < 16:
        problem = 'Update the device to iOS or iPadOS 16 or later.'
    elif props.get('developerModeStatus') == 'disabled':
        problem = 'Developer Mode is off. ' + PAIR
    elif tunnel == 'connected' and props.get('ddiServicesAvailable') is False:
        problem = 'Developer services unavailable. Unlock the device and let Xcode prepare it for development.'
    return Device(identifier, props.get('name') or kind, problem, udid)


def devices(target: str) -> list[Device]:
    if sys.platform != 'darwin':
        raise ValueError(XCODE)
    with tempfile.TemporaryDirectory(prefix='eidos-devices-') as directory:
        output = Path(directory) / 'devices.json'
        try:
            build.run('xcrun', 'devicectl', 'list', 'devices', '--quiet', '--timeout', '15',
                      '--json-output', output, timeout=25)
            rows = json.loads(output.read_text(encoding='utf-8'))['result']['devices']
            return [d for row in rows if (d := _device(row, target)) is not None]
        except (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError, AttributeError) as error:
            raise ValueError(f'Cannot read the CoreDevice device list. {XCODE} {PAIR}') from error


def check(source: Path, device: Optional[Device]) -> list[str]:
    if sys.platform != 'darwin':
        return [XCODE]
    issues = []
    try:
        for tool in ('devicectl', 'swiftc', 'clang'):
            build.capture('xcrun', '--find', tool)
        build.capture('xcrun', '--sdk', 'iphoneos', '--show-sdk-path')
    except (OSError, subprocess.SubprocessError):
        issues.append(XCODE)
    try:
        settings = build.apple_settings(source, mobile=True)
        identity = settings.get('signing_identity')
        profile = settings.get('_profile')
        if not identity or not profile:
            return issues + [SIGNING]
        if not profile.get('ProvisionsAllDevices'):
            if not profile.get('ProvisionedDevices'):
                issues.append('The profile does not allow device installation. ' + SIGNING)
            elif device and device.udid not in profile['ProvisionedDevices']:
                issues.append(f'Register {device.name} in your team and regenerate the profile for its UDID.')
        installed = build.capture('security', 'find-identity', '-v', '-p', 'codesigning')
        allowed = {hashlib.sha1(cert).hexdigest() for cert in profile.get('DeveloperCertificates', [])}
        matches = [fingerprint.lower() for fingerprint, name in
                   re.findall(r'([A-Fa-f0-9]{40}) "([^"]+)"', installed)
                   if identity.lower() == fingerprint.lower() or identity in name]
        if not matches:
            issues.append('No valid signing identity with a private key matches. ' + SIGNING)
        elif len(set(matches)) > 1:
            issues.append("Multiple signing identities match. Choose the certificate fingerprint from "
                          "'security find-identity -v -p codesigning' as signing_identity.")
        elif matches[0] not in allowed:
            issues.append('The profile does not include the selected signing certificate. ' + SIGNING)
    except (OSError, subprocess.SubprocessError, ValueError, plistlib.InvalidFileException) as error:
        issues.append(f'Cannot validate Apple signing ({error}). {SIGNING}')
    return issues


def deploy(source: Path, device: Device) -> None:
    config = build.metadata(source)
    build.apple(source, config['target'])
    for step, args in (
        ('install', ['install', 'app', '--device', device.id, source / 'build/Eidos.app']),
        ('launch', ['process', 'launch', '--device', device.id, '--terminate-existing', config['identifier']]),
    ):
        try:
            build.run('xcrun', 'devicectl', 'device', *args)
        except (OSError, subprocess.SubprocessError) as error:
            raise ValueError(f'Could not {step} on {device.name}. {PAIR} Check the app signature and profile.') from error
