#!/usr/bin/env python3
"""Build and run a visible, display-linked native/Eidos comparison on the built-in screen."""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path
from summarize_visible import summarize

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'scripts'))
from benchmark_environment import environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('directory', type=Path, help='New output directory; retains the dedicated instrumentable app')
parser.add_argument('--warmup', type=int, default=120)
parser.add_argument('--samples', type=int, default=600)
parser.add_argument('--reverse', action='store_true')
parser.add_argument('--capture-composition', action='store_true', help='Separate instrumented run using only this process window')
parser.add_argument('--prepare-only', action='store_true')
args = parser.parse_args()
if args.warmup < 0 or args.samples < 2:
    parser.error('warmup must be nonnegative and samples at least two')
output = args.directory.resolve()
output.mkdir(parents=True, exist_ok=True)
source = output / 'native'
if source.exists():
    parser.error('native output already exists; choose a new directory')
metadata = environment('macos', 'built-in display', 'AppKit/CoreGraphics/CADisplayLink')
metadata.update(composition_capture_requested=args.capture_composition, attachment='one visible window on the built-in display; native and Eidos cases sequential',
                presentation_measured=False, scheduling='NSWindow CADisplayLink, requested fixed120 Hz',
                paint='ordinary deferred AppKit drawing; no forced synchronous display',
                power_before=subprocess.check_output(['pmset', '-g', 'custom'], text=True),
                power_source_before=subprocess.check_output(['pmset', '-g', 'batt'], text=True),
                load_before=subprocess.check_output(['uptime'], text=True),
                swift_compiler=subprocess.check_output(['xcrun', 'swiftc', '--version'], text=True),
                sdk_version=subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-version'], text=True))
subprocess.run(['cargo', 'run', '--quiet', '-p', 'eidos-cli', '--', 'build',
                str(ROOT / 'examples/rust-native-bench/Cargo.toml'), '--target', 'macos', '--out', str(source)], cwd=ROOT, check=True)
for path in (ROOT / 'backends/apple').glob('*.swift'):
    if path.name == 'ApplicationNative.swift':
        continue
    shutil.copy2(path, source / path.name)
for name in ('Baseline.swift', 'Comparison.swift', 'VisiblePacing.swift', 'WindowComposition.swift'):
    shutil.copy2(Path(__file__).with_name(name), source / name)
config_path = source / 'eidos-build.json'
config = json.loads(config_path.read_text())
config.update(identifier='dev.eidos.promotion', title='Eidos Visible Pacing')
config_path.write_text(json.dumps(config, indent=2) + '\n')
main = source / 'main.swift'
text, count = re.subn(r'  let application = NSApplication.shared.*?  application.run\(\)', '''  if #available(macOS 14.0, *) {
    let application = NSApplication.shared
    let pacing = VisiblePacing()
    application.delegate = pacing
    application.setActivationPolicy(.regular)
    application.run()
  } else { fatalError("Visible pacing requires macOS14 or newer") }''', main.read_text(), flags=re.DOTALL)
assert count == 1
main.write_text(text)
drawing = source / 'Drawing.swift'
text = drawing.read_text()
needle = '    override func draw(_ dirtyRect: NSRect) {\n'
assert text.count(needle) == 1
text = text.replace(needle, needle + '      let pacingStart = pacingDrawBegin()\n      defer { pacingDrawEnd(pacingStart) }\n')
drawing.write_text(text)
metadata['instrumentation'] = 'Generated entry point replaced by VisiblePacing; generated NativeCanvas.draw wrapped in timing/signposts. Production backend files are unchanged. Baseline canvas uses identical draw timing hooks.'
metadata['owning_backend_sha256'] = {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
    for path in sorted((ROOT / 'backends/apple').glob('*.swift'))}
metadata['generated_source_sha256'] = {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
    for path in sorted(source.iterdir()) if path.is_file()}
subprocess.run([sys.executable, str(ROOT / 'scripts/build.py'), 'macos', str(source)], check=True)
executable = source / 'build/Eidos.app/Contents/MacOS/Eidos'
metadata['binary_sha256'] = hashlib.sha256(executable.read_bytes()).hexdigest()
raw = output / 'raw.json'
command = [str(executable), '--warmup', str(args.warmup), '--samples', str(args.samples), '--output', str(raw)]
if args.reverse:
    command.append('--reverse')
if args.capture_composition:
    command.append('--capture-composition')
(output / 'environment.json').write_text(json.dumps(metadata, indent=2) + '\n')
(output / 'launch.json').write_text(json.dumps(command, indent=2) + '\n')
print('Prepared:', executable, flush=True)
if not args.prepare_only:
    subprocess.run(command, check=True, timeout=max(120, (args.warmup + args.samples) * 12 / 20))
    result = json.loads(raw.read_text())
    assert result['completed'] and len(result['cases']) == 12
    if args.capture_composition:
        capture = result['composition_capture']
        assert capture['samples'] and not capture['errors'] and capture['omitted_metadata_samples'] == 0
    for case in result['cases']:
        assert len(case['callbacks']) == args.samples
        if case['operation'] == 'drawing':
            assert case['canvas_draw_callbacks'], 'Visible canvas produced no draw callbacks'
        assert all(row['window_screen_id'] == result['screen']['display_id'] and row['window_visible'] for row in case['callbacks'])
    metadata['power_source_after'] = subprocess.check_output(['pmset', '-g', 'batt'], text=True)
    metadata['load_after'] = subprocess.check_output(['uptime'], text=True)
    result['environment'] = metadata
    (output / 'summary.json').write_text(json.dumps(summarize(result), indent=2) + '\n')
    (output / 'comparison.json').write_text(json.dumps(result, indent=2) + '\n')
    print('Saved:', output / 'comparison.json')
