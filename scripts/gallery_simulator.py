"""Apple simulator deployment uses the same UIKit app with a simulator toolchain."""
import json
import platform
import subprocess

import build
from gallery_devices import Device

SETUP = ('Install Xcode with an iOS simulator runtime on an Apple silicon Mac. '
         'Select Xcode under Settings > Locations > Command Line Tools, '
         'then open Simulator and boot the target iPhone or iPad.')


def devices(target):
    family = 'iPad' if target == 'ipados-simulator' else 'iPhone'
    try:
        result = json.loads(build.capture('xcrun', 'simctl', 'list', 'devices', 'booted', '-j'))
        return [Device(row['udid'], row['name'])
                for runtime, rows in result['devices'].items() if '.iOS-' in runtime
                for row in rows if row.get('isAvailable', True)
                and row.get('deviceTypeIdentifier', '').split('.')[-1].startswith(family)]
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        raise ValueError(SETUP) from error


def check(source, device):
    if platform.machine() != 'arm64':
        return [SETUP]
    try:
        build.capture('xcrun', '--sdk', 'iphonesimulator', '--show-sdk-path')
        build.capture('xcrun', '--find', 'swiftc')
    except (OSError, subprocess.SubprocessError):
        return [SETUP]
    return []


def deploy(source, device):
    config = build.metadata(source)
    build.apple(source, config['target'] + '-simulator')
    try:
        build.run('xcrun', 'simctl', 'install', device.id, source / 'build/Eidos.app')
        build.run('xcrun', 'simctl', 'launch', '--terminate-running-process', device.id, config['identifier'])
    except subprocess.CalledProcessError as error:
        raise ValueError(f'Could not deploy to {device.name}. {SETUP}') from error
