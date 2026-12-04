#!/usr/bin/env python3
"""Relink a Chromium component with an independent Eidos Keychain identity."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import struct
import subprocess
import signal
import time


def digest(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(4 * 1024 * 1024), b''):
            result.update(block)
    return result.hexdigest()


def uuid(path):
    with path.open('rb') as stream:
        header = stream.read(32)
        if header[:4] != b'\xcf\xfa\xed\xfe':
            raise ValueError(f'Expected a 64-bit Mach-O: {path}')
        data = header + stream.read(struct.unpack_from('<I', header, 20)[0])
    offset = 32
    for _ in range(struct.unpack_from('<I', header, 16)[0]):
        command, size = struct.unpack_from('<II', data, offset)
        if command == 0x1b:
            return data[offset + 8:offset + 24].hex()
        offset += size
    raise ValueError(f'Mach-O UUID missing: {path}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--engine-out', type=Path, required=True)
    parser.add_argument('--app', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--build', action='store_true', help='Run the prepared compile and link after checking all inputs')
    args = parser.parse_args()
    engine = args.engine_out.resolve(strict=True)
    work = args.out.resolve()
    app = args.app.resolve(strict=True)
    if work == engine or engine in work.parents or work in engine.parents:
        raise ValueError('Output must be outside the engine tree')
    work.mkdir(parents=True, exist_ok=True)
    receipt = work / 'plan.json'
    if args.build:
        plan = json.loads(receipt.read_text())
        if plan['engine'] != str(engine) or plan['app'] != str(app):
            raise ValueError('Prepared build paths changed')
        verify(plan['inputs'])
        temporary = work / 'tmp'
        temporary.mkdir(exist_ok=True)
        policy = ('(version 1) (allow default) (deny file-write*) '
                  f'(allow file-write* (subpath {json.dumps(str(work))}) (literal "/dev/null"))')
        env = dict(os.environ, PYTHONDONTWRITEBYTECODE='1', TOOL_VERSION=plan['tool_version'], TMPDIR=str(temporary))
        result = {'compile': None, 'link': None, 'inputs_unchanged': False}
        terminal = {'started': time.time(), 'steps': [], 'complete': False, 'plan_sha256': digest(receipt)}
        def save():
            (work / 'terminal.json').write_text(json.dumps(terminal, indent=2) + '\n')
        try:
            for phase in ('compile', 'link'):
                with (work / (phase + '.log')).open('w') as log:
                    process = subprocess.Popen(['/usr/bin/sandbox-exec', '-p', policy, *plan[phase]], cwd=engine, env=env, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
                    step = {'phase': phase, 'pid': process.pid, 'pgid': os.getpgid(process.pid), 'started': time.time()}
                    terminal['steps'].append(step)
                    save()
                    try:
                        result[phase] = process.wait(timeout=600)
                    except BaseException:
                        if process.poll() is None:
                            os.killpg(process.pid, signal.SIGTERM)
                            try:
                                process.wait(timeout=10)
                            except subprocess.TimeoutExpired:
                                os.killpg(process.pid, signal.SIGKILL)
                                process.wait()
                        raise
                    finally:
                        step.update(returncode=process.returncode, terminal=time.time())
                        save()
                if result[phase] != 0:
                    raise RuntimeError(f'{phase} failed; inspect {work / (phase + ".log")}')
            terminal['complete'] = True
        finally:
            terminal['terminal'] = time.time()
            try:
                verify(plan['inputs'])
                result['inputs_unchanged'] = True
            finally:
                (work / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
                save()
        print(work / 'libchrome_dll.dylib')
        return
    metadata_before = {str(path): digest(path) for path in [engine / '.ninja_log', engine / '.ninja_deps'] if path.is_file()}
    source = engine.parent.parent / 'components/os_crypt/common/keychain_password_mac.mm'
    text = source.read_text()
    for value in ('Chromium Safe Storage', 'Chromium'):
        if text.count('"' + value + '"') != 1:
            raise ValueError('Unsupported Keychain source')
    patched = text.replace('"Chromium Safe Storage"', '"Eidos Chromium Browser Safe Storage"').replace('"Chromium"', '"Eidos Chromium Browser"')
    patched_path = work / source.name
    patched_path.write_text(patched)
    object_name = 'obj/components/os_crypt/common/keychain_password_mac/keychain_password_mac.o'
    compile_args = shlex.split(subprocess.check_output(['ninja', '-C', str(engine), '-t', 'commands', '-s', object_name], text=True).strip())
    for flag, destination in [('-MF', work / 'keychain_password_mac.o.d'), ('-o', work / 'keychain_password_mac.o'), ('-c', patched_path)]:
        compile_args[compile_args.index(flag) + 1] = str(destination)
    compile_args = [('-fcrash-diagnostics-dir=' + str(work / 'crashreports')) if x.startswith('-fcrash-diagnostics-dir=') else x for x in compile_args]
    original_link = subprocess.check_output(['ninja', '-C', str(engine), '-t', 'commands', '-s', 'libchrome_dll.dylib'], text=True).strip()
    raw = shlex.split(original_link)
    tool_version = raw.pop(0).split('=', 1)[1]
    database = json.loads(subprocess.check_output(['ninja', '-C', str(engine), '-t', 'compdb', '-x', 'solink']))
    row = next(row for row in database if row['output'] == 'libchrome_dll.dylib')
    response_index = next(i for i, value in enumerate(raw) if value.startswith('@') and value.endswith('.rsp'))
    before, after = original_link.split(raw[response_index])
    if not row['command'].startswith(before) or not row['command'].endswith(after):
        raise ValueError('Unexpected expanded response format')
    response = shlex.split(row['command'][len(before):-len(after)])
    if response.count(object_name) != 1:
        raise ValueError('Keychain object must appear exactly once in link')
    files = set()
    for value in response + raw:
        if value.endswith(('.o', '.a', '.rlib', '.dylib')) and not value.startswith('-'):
            candidate = engine / value
            if not candidate.is_file():
                raise ValueError(f'Link input missing: {candidate}')
            files.add(candidate.resolve())
    # The existing component cohort must match the app before changing one library.
    compatibility = {}
    for library in sorted(path for path in files if path.suffix == '.dylib'):
        copied = app / 'Contents/Frameworks' / library.name
        if not copied.exists():
            copied = app.parent / library.name
        if not copied.exists():
            raise ValueError(f'Engine component missing: {library.name}')
        identity = uuid(library)
        if library.name != 'libchrome_dll.dylib' and identity != uuid(copied):
            raise ValueError(f'Component mismatch: {copied.name}')
        compatibility[library.name] = {'engine_uuid': identity, 'copy_uuid': uuid(copied)}
    response[response.index(object_name)] = str(work / 'keychain_password_mac.o')
    response_path = work / 'link.rsp'
    response_path.write_text(' '.join(shlex.quote(x) for x in response))
    raw[response_index] = '@' + str(response_path)
    raw[raw.index('-o') + 1] = str(work / 'libchrome_dll.dylib')
    raw = [('-Wcrl,tocname,' + str(work / 'libchrome_dll.dylib.TOC')) if x.startswith('-Wcrl,tocname,') else x for x in raw]
    dependencies = subprocess.check_output(['ninja', '-C', str(engine), '-t', 'deps', object_name], text=True)
    for line in dependencies.splitlines():
        if line.startswith('    '):
            dependency = (engine / line.strip()).resolve()
            if dependency.is_file():
                files.add(dependency)
    files.update(engine.rglob('*.ninja'))
    files.update(path for path in [engine / '.ninja_log', engine / '.ninja_deps', engine / 'args.gn'] if path.is_file())
    files.add(Path(__file__).resolve())
    files.update([source, patched_path, response_path, engine / 'build.ninja', engine / 'toolchain.ninja', (engine / compile_args[0]).resolve(), (engine / raw[1]).resolve()])
    # Freeze graph, compiler, sources, link objects and component libraries by content.
    inputs = {str(path): digest(path) for path in sorted(files)}
    plan = {'engine': str(engine), 'app': str(app), 'tool_version': tool_version, 'compile': compile_args, 'link': raw, 'inputs': inputs, 'components': compatibility}
    verify(metadata_before)
    receipt.write_text(json.dumps(plan, indent=2) + '\n')
    print(f'Prepared {len(inputs)} immutable inputs; no compiler launched')


def verify(inputs):
    for name, expected in inputs.items():
        if digest(Path(name)) != expected:
            raise RuntimeError(f'Build input changed: {name}')


if __name__ == '__main__':
    main()
