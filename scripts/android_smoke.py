#!/usr/bin/env python3
"""Run app-scoped instrumentation against a generated native example."""
import os
import json
from pathlib import Path
import sys
import tempfile
import zipfile
from build import run, latest, ROOT

sdk = Path(os.environ['ANDROID_HOME'])
tools = latest(sdk / 'build-tools')
android_jar = latest(sdk / 'platforms') / 'android.jar'
source = Path(sys.argv[1]).resolve()
serial = sys.argv[2]
identifier = json.loads((source / 'eidos-build.json').read_text(encoding='utf-8'))['identifier']
mode = sys.argv[3] if len(sys.argv) > 3 else 'tasks'
class_name = {'tasks': 'TasksInstrumentation', 'appearance': 'AppearanceInstrumentation', 'features': 'VirtualDrawingInstrumentation', 'integration': 'NativeIntegrationInstrumentation', 'services': 'SystemServicesInstrumentation', 'layout': 'LayoutInstrumentation', 'gallery': 'GalleryInstrumentation'}[mode]
with tempfile.TemporaryDirectory(prefix='eidos-android-test-') as directory:
    build = Path(directory)
    classes = build / 'classes'; classes.mkdir()
    run('javac', '-source', '8', '-target', '8', '-classpath', android_jar, '-d', classes, Path(__file__).with_name(class_name + '.java'))
    run(tools / 'd8', '--lib', android_jar, '--min-api', '26', '--output', build, *classes.rglob('*.class'))
    manifest = build / 'AndroidManifest.xml'
    manifest.write_text(f'<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="dev.eidos.test"><uses-sdk android:minSdkVersion="26"/><application/><instrumentation android:name=".{class_name}" android:targetPackage="{identifier}"/></manifest>', encoding='utf-8')
    apk = build / 'test.apk'
    run(tools / 'aapt2', 'link', '-I', android_jar, '--manifest', manifest, '-o', apk)
    with zipfile.ZipFile(apk, 'a') as output: output.write(build / 'classes.dex', 'classes.dex')
    run(tools / 'apksigner', 'sign', '--ks', ROOT / 'target/android-debug.keystore', '--ks-pass', 'pass:android', apk)
    adb = sdk / 'platform-tools/adb'
    run(adb, '-s', serial, 'install', '-r', apk)
    import subprocess
    result = subprocess.check_output([str(adb), '-s', serial, 'shell', 'am', 'instrument', '-w', 'dev.eidos.test/.' + class_name], text=True)
    if mode == 'services':
        (source / 'build/services-check-runtime.log').write_text(result)
    print(result)
    if ('Eidos ' + mode + ' PASS') not in result: raise SystemExit(1)
