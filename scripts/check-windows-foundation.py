#!/usr/bin/env python3
"""Build and check Windows native extensions and worker dispatch in a developer prompt."""
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import json

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('eidos_build', ROOT / 'scripts' / 'build.py')
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)


def main():
    if sys.platform != 'win32':
        raise SystemExit('Run in an MSVC developer prompt matching the Rust toolchain on Windows.')
    output = ROOT / 'build' / 'windows-foundation'
    output.mkdir(parents=True, exist_ok=True)
    for app, fixture in [('native-studio', 'host'), ('async-catalog', 'async')]:
        with tempfile.TemporaryDirectory(prefix=app + "-", dir=output) as temporary:
            source = Path(temporary) / app
            build.run('cargo', 'run', '--quiet', '-p', 'eidos-cli', '--', 'build',
                      ROOT / 'examples' / f'rust-{app}' / 'Cargo.toml', '--target', 'windows', '--out', source)
            build.windows(source)
            triple = build.capture('rustc', '-vV').split('host: ')[1].splitlines()[0]
            library = build.rust(source, triple)
            executable = source / 'build' / f'check-{fixture}.exe'
            build.run('cl', '/nologo', '/O2', '/std:c++17', '/EHsc', '/utf-8', '/DUNICODE', '/D_UNICODE',
                      '/DEIDOS_WINDOWS_MAIN="main.cpp"', '/I' + str(source), '/I' + str(ROOT / 'include'),
                      ROOT / 'scripts' / f'check-windows-{fixture}.cpp', *build.native_sources(source, 'windows'),
                      library, 'user32.lib', 'gdi32.lib', 'advapi32.lib', 'userenv.lib', 'ws2_32.lib',
                      'ntdll.lib', 'bcrypt.lib', 'synchronization.lib', 'ole32.lib', 'oleacc.lib',
                      'uuid.lib', 'shell32.lib', '/Fe' + str(executable), '/link', '/MANIFEST:EMBED',
                      '/MANIFESTINPUT:' + str(source / 'eidos.manifest'), cwd=source / 'build')
            subprocess.run([str(executable)], check=True)
            metadata_path = source / 'eidos-build.json'
            metadata = json.loads(metadata_path.read_text(encoding='utf-8'))
            metadata.setdefault('native', {})['entry'] = 'external'
            metadata_path.write_text(json.dumps(metadata), encoding='utf-8')
            build.windows(source)
            consumer = source / 'build' / 'check-dll.exe'
            build.run('cl', '/nologo', '/std:c++17', '/EHsc', ROOT / 'scripts' / 'check-windows-dll.cpp',
                      'user32.lib', 'ole32.lib', '/Fe' + str(consumer), cwd=source / 'build')
            subprocess.run([str(consumer), str(source / 'build' / 'EidosHost.dll')], check=True)

    build.run('cargo', 'build', '--release', '-p', 'eidos', '--example', 'closing_failure')
    import os
    target = Path(os.environ.get('CARGO_TARGET_DIR', ROOT / 'target')).resolve()
    executable = output / 'check-closing.exe'
    build.run('cl', '/nologo', '/std:c++17', '/EHsc', '/DUNICODE', '/D_UNICODE',
              '/DEIDOS_WINDOWS_MAIN="main.cpp"', '/I' + str(ROOT / 'backends' / 'windows'),
              '/I' + str(ROOT / 'include'), ROOT / 'scripts' / 'check-windows-closing.cpp',
              target / 'release' / 'examples' / 'closing_failure.lib',
              'user32.lib', 'gdi32.lib', 'advapi32.lib', 'userenv.lib', 'ws2_32.lib',
              'ntdll.lib', 'bcrypt.lib', 'synchronization.lib', 'ole32.lib', 'oleacc.lib',
              'uuid.lib', 'shell32.lib', '/Fe' + str(executable), cwd=output)
    subprocess.run([str(executable)], check=True)



if __name__ == '__main__':
    main()
