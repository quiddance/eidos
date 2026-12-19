"""Install a development-only native Gallery receiver using the regular app packager."""
from pathlib import Path
import re

import build
import gallery_android
import gallery_apple
import gallery_simulator
from gallery_devices import Device


def _redirect(header: str, prefix: str) -> str:
    # Clang keeps the original C and Swift names but links the receiver's exports.
    declarations = r'^(\w+\s+\*?eidos_(\w+)\([^()]*\));'
    return re.sub(declarations, rf'\1 __asm__("{prefix}gallery_\2");', header, flags=re.M)


def install(source: Path, target: str, device: Device, port: int, secret: str):
    if not 1 <= port <= 65535 or not re.fullmatch('[a-fA-F0-9]{64}', secret):
        raise ValueError('Invalid Gallery receiver connection settings')
    if target == 'android':
        runner = gallery_android
    elif target in ('ios', 'ipados'):
        runner = gallery_apple
    elif target in ('ios-simulator', 'ipados-simulator'):
        runner = gallery_simulator
    else:
        raise ValueError(f'Unsupported Gallery receiver target: {target}')
    settings = {
        'EIDOS_GALLERY_IDENTIFIER': build.metadata(source)['identifier'],
        'EIDOS_GALLERY_SECRET': secret,
        'EIDOS_GALLERY_PORT': str(port),
    }
    header = source / 'eidos_ui.h'
    originals = {header: header.read_text(encoding='utf-8')}
    token = build.gallery_receiver.set(settings)
    try:
        header.write_text(_redirect(originals[header], '' if target == 'android' else '_'), encoding='utf-8')
        if target == 'android':
            manifest = source / 'AndroidManifest.xml'
            originals[manifest] = manifest.read_text(encoding='utf-8')
            if 'android.permission.INTERNET' not in originals[manifest]:
                permission = '<uses-permission android:name="android.permission.INTERNET"/>'
                manifest.write_text(originals[manifest].replace('<application', permission + '\n  <application', 1),
                                    encoding='utf-8')
        runner.deploy(source, device)
    finally:
        build.gallery_receiver.reset(token)
        for path, original in originals.items():
            path.write_text(original, encoding='utf-8')
