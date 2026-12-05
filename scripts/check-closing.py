#!/usr/bin/env python3
"""Run the real Rust failing-Closing fixture against production native hosts."""
import argparse,json,os,re,shlex,shutil,subprocess,sys,tempfile,time
from pathlib import Path
import build
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('target');p.add_argument('source',type=Path);p.add_argument('--device');a=p.parse_args()
identifier='dev.eidos.closingfixture'
def fixture_library(source,target):
    directory=Path(os.environ.get('CARGO_TARGET_DIR',ROOT/'target')).resolve()
    subprocess.run(['cargo','build','--manifest-path',str(ROOT/'Cargo.toml'),'-p','eidos','--example','closing_failure','--release','--target',target,'--target-dir',str(directory)],check=True)
    return directory/target/'release/examples/libclosing_failure.a'
build.rust=fixture_library
with tempfile.TemporaryDirectory(prefix='eidos-closing-') as directory:
    source=Path(directory)/'app';shutil.copytree(a.source,source,ignore=shutil.ignore_patterns('build'))
    family='linux' if a.target=='linux' else 'android' if a.target=='android' else 'apple'
    for file in (ROOT/'backends'/family).iterdir():
        if file.is_file():shutil.copy2(file,source/file.name)
    config=json.loads((source/'eidos-build.json').read_text());config['native']={};config['identifier']=identifier;config['title']='Closing failure fixture'
    (source/'eidos-build.json').write_text(json.dumps(config))
    if family=='apple':
        shutil.copy2(ROOT/'scripts/ClosingCheck.swift',source/'ClosingCheck.swift')
        main=source/'main.swift';text=main.read_text()
        if a.device:
            marker='  final class ViewController: UIViewController {'
            text=text.replace(marker,marker+'\n override func viewDidAppear(_ animated: Bool) { super.viewDidAppear(animated); Task { @MainActor in await closingCheck(self.host) } }')
        else:
            marker='      NSApp.activate(ignoringOtherApps: true)'
            text=text.replace(marker,marker+'\n Task { @MainActor in await closingCheck(self.host) }')
        main.write_text(text);build.apple(source,a.target)
        if a.device:
            subprocess.run(['xcrun','simctl','install',a.device,str(source/'build/Eidos.app')],check=True)
            command=['xcrun','simctl','launch','--console',a.device,identifier]
        else:command=[str(source/'build/Eidos.app/Contents/MacOS/Eidos')]
        try:result=subprocess.run(command,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=30)
        finally:
            if a.device:subprocess.run(['xcrun','simctl','uninstall',a.device,identifier],check=True)
        print(result.stdout);assert result.returncode==0 and 'PASS: closing failure' in result.stdout
    elif family=='linux':
        config['native']={'entry':'external'};(source/'eidos-build.json').write_text(json.dumps(config));build.linux(source)
        flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','gtk4'],text=True))
        executable=Path(directory)/'check'
        subprocess.run(['cc','-O2','-I',str(source),'-I',str(ROOT/'include'),str(ROOT/'scripts/check-linux-closing.c'),'-L',str(source/'build'),'-lEidosHost','-Wl,-rpath,'+str(source/'build'),*flags,'-o',str(executable)],check=True)
        runtime=f'/run/user/{os.getuid()}';os.environ.setdefault('XDG_RUNTIME_DIR',runtime);os.environ.setdefault('WAYLAND_DISPLAY','wayland-0');os.environ.setdefault('DBUS_SESSION_BUS_ADDRESS',f'unix:path={runtime}/bus')
        result=subprocess.run([str(executable)],text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=30)
        print(result.stdout);assert result.returncode==0 and 'PASS: closing failure' in result.stdout and 'Gtk-WARNING' not in result.stdout
    else:
        shutil.copy2(ROOT/'scripts/ClosingFixture.java',source/'ClosingFixture.java')
        manifest=source/'AndroidManifest.xml';text=re.sub(r'package="[^"]+"', 'package="'+identifier+'"', manifest.read_text()).replace('android:name=".EidosHost"','android:name="dev.eidos.ClosingFixture"').replace('android:name="dev.eidos.EidosHost"','android:name="dev.eidos.ClosingFixture"');manifest.write_text(text)
        with (source/'bridge.c').open('a') as output:output.write('\nextern size_t eidos_test_cleanup_count(void);\nextern size_t eidos_test_cancelled_count(void);\nJNIEXPORT jlong JNICALL Java_dev_eidos_ClosingFixture_cleanupCount(JNIEnv*e,jclass c){(void)e;(void)c;return eidos_test_cleanup_count();}\nJNIEXPORT jlong JNICALL Java_dev_eidos_ClosingFixture_cancelledCount(JNIEnv*e,jclass c){(void)e;(void)c;return eidos_test_cancelled_count();}\n')
        build.android(source);adb=Path(os.environ['ANDROID_HOME'])/'platform-tools/adb'
        subprocess.run([str(adb),'-s',a.device,'install','-r',str(source/'build/Eidos.apk')],check=True)
        try:
            subprocess.run([str(adb),'-s',a.device,'shell','am','start','-n',identifier+'/dev.eidos.ClosingFixture'],check=True)
            result=''
            for _ in range(60):
                time.sleep(.1);read=subprocess.run([str(adb),'-s',a.device,'shell','cat',f'/sdcard/Android/data/{identifier}/files/closing-check.txt'],text=True,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
                result=read.stdout
                if 'PASS: closing failure' in result:break
            print(result);assert 'PASS: closing failure' in result
        finally:subprocess.run([str(adb),'-s',a.device,'uninstall',identifier],check=True)
