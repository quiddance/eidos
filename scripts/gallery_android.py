"""Android device support for Eidos Gallery."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from typing import Optional

import build
from gallery_devices import Device


def _sdk():
    default = Path.home() / ('Library/Android/sdk' if sys.platform == 'darwin' else 'Android/Sdk')
    configured = os.environ.get('ANDROID_HOME')
    candidates = [Path(p).expanduser() for p in (configured, os.environ.get('ANDROID_SDK_ROOT')) if p]
    root = next((p for p in candidates + [default] if p.is_dir()), default)
    if root.is_dir() and str(root) != configured:
        if configured:
            print(f'ANDROID_HOME points to a missing directory. Using {root} for this run. '
                  f'Set ANDROID_HOME to {root} in your shell.', file=sys.stderr)
        os.environ['ANDROID_HOME'] = str(root)
    return root


def _adb():
    path = _sdk() / 'platform-tools/adb'
    if path.is_file() and os.access(path, os.X_OK):
        return str(path)
    adb = shutil.which('adb')
    if not adb:
        raise ValueError('Install Android SDK Platform-Tools in Android Studio SDK Manager '
                         'or run sdkmanager "platform-tools". Set ANDROID_HOME to the SDK directory.')
    return adb


def _run(*args, timeout=15):
    try:
        result = subprocess.run([_adb(), *args], capture_output=True, text=True, timeout=timeout)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise ValueError(f'Could not run adb. Check Android Platform-Tools and reconnect the device. {exc}') from exc
    output = (result.stdout + '\n' + result.stderr).strip()
    if result.returncode or re.search(r'^(?:Failure|Error|Exception|Status: (?!ok))', output, re.M):
        hint = 'Unlock and reconnect the device, enable USB debugging and approve the computer.'
        if 'INSTALL_FAILED_UPDATE_INCOMPATIBLE' in output:
            hint = 'Use the original signing key or a different Gallery package identifier.'
        raise ValueError(f'adb failed. {output}\n{hint}')
    return result.stdout.strip()


def devices() -> list[Device]:
    result = []
    for line in _run('devices', '-l').splitlines():
        if not line or line.startswith(('List of devices', '*')):
            continue
        fields = line.split()
        if len(fields) < 2:
            continue
        serial, state = fields[:2]
        model = next((s[6:].replace('_', ' ') for s in fields[2:] if s.startswith('model:')), 'Android')
        problem = ''
        if state == 'unauthorized':
            problem = 'Unauthorized. Unlock the device and accept the USB debugging prompt.'
        elif 'no permissions' in line:
            problem = 'No USB permissions. Install Android udev rules and reconnect the device.'
        elif state != 'device':
            problem = f'{state}. Reconnect the device and enable USB debugging.'
        result.append(Device(serial, model, problem))
    return result


def _latest(directory):
    try:
        return build.latest(directory)
    except (OSError, ValueError):
        return None


def check(source: Path, device: Optional[Device]) -> list[str]:
    issues = []
    if sys.platform not in ('darwin', 'linux'):
        issues.append('Build Android Gallery on macOS or Linux.')
    sdk = _sdk()
    if not sdk.is_dir():
        issues.append('Install Android Studio from https://developer.android.com/studio and open Tools > SDK Manager. '
                      'Set ANDROID_HOME to the Android SDK Location shown there. For sdkmanager install '
                      'Android SDK Command-line Tools and add "$ANDROID_HOME/cmdline-tools/latest/bin" to PATH.')
    try:
        _adb()
    except ValueError as error:
        issues.append(str(error))
    try:
        javac = subprocess.run(['javac', '-version'], capture_output=True, text=True, timeout=10)
        if javac.returncode or not all(shutil.which(tool) for tool in ('java', 'keytool')):
            raise ValueError
    except (OSError, ValueError, subprocess.TimeoutExpired):
        issues.append('Install a JDK (for example JDK 21), set JAVA_HOME to its directory '
                      'and add "$JAVA_HOME/bin" to PATH for java, javac and keytool.')
    platform = _latest(sdk / 'platforms')
    if not platform or not (platform / 'android.jar').is_file():
        issues.append('Install the Android SDK Platform with sdkmanager "platforms;android-36".')
    tools = _latest(sdk / 'build-tools')
    if not tools or not all(os.access(tools / name, os.X_OK) for name in ('d8', 'aapt2', 'zipalign', 'apksigner')):
        issues.append('Install Android SDK Build-Tools with sdkmanager "build-tools;36.0.0".')
    explicit = os.environ.get('ANDROID_NDK_HOME')
    ndk = Path(explicit) if explicit else _latest(sdk / 'ndk')
    host = 'darwin-x86_64' if sys.platform == 'darwin' else 'linux-x86_64'
    if not ndk or not os.access(ndk / 'toolchains/llvm/prebuilt' / host / 'bin/aarch64-linux-android26-clang', os.X_OK):
        issues.append('Install NDK (Side by side) in Android Studio SDK Manager. '
                      'Set ANDROID_NDK_HOME to the NDK version directory or unset it for automatic detection.')
    if device and not device.problem:
        try:
            args = ('-s', device.id, 'shell', 'getprop')
            api = _run(*args, 'ro.build.version.sdk')
            abis = _run(*args, 'ro.product.cpu.abilist')
            if not api.isdigit() or int(api) < 26:
                issues.append(f'Choose an Android 8.0 (API 26) or newer device. Reported API {api!r}.')
            if 'arm64-v8a' not in abis.split(','):
                issues.append(f'Choose an ARM64 Android device or emulator. Reported ABIs {abis!r}.')
        except ValueError as error:
            issues.append(str(error))
    return issues


def deploy(source: Path, device: Device) -> None:
    identifier = build.metadata(source)['identifier']
    build.android(source)
    args = ('-s', device.id)
    _run(*args, 'install', '-r', str(source / 'build/Eidos.apk'), timeout=180)
    _run(*args, 'shell', 'am', 'start', '-W', '-n', f'{identifier}/dev.eidos.EidosHost', timeout=60)
