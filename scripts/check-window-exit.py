#!/usr/bin/env python3
"""Verify normal macOS last-window termination with an exact owned process observer."""
import argparse, json, os, select, shutil, signal, subprocess, sys, tempfile, time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser(description=__doc__);p.add_argument('source',type=Path)
m=p.add_mutually_exclusive_group();m.add_argument('--build-only',action='store_true');m.add_argument('--run-only',action='store_true');args=p.parse_args()
source=args.source.resolve();output=source/'build';fixture=output/'window-exit-fixture.app'
if not args.run_only:
    with tempfile.TemporaryDirectory(prefix='eidos-window-exit-') as directory:
        target=Path(directory)/'app';shutil.copytree(source,target,ignore=shutil.ignore_patterns('build'))
        for file in (ROOT/'backends/apple').glob('*.swift'):
            if file.name!='ApplicationNative.swift':shutil.copy2(file,target/file.name)
        shutil.copy2(ROOT/'scripts/WindowExitCheck.swift',target/'WindowExitCheck.swift')
        main=target/'main.swift';text=main.read_text();marker='      NSApp.activate(ignoringOtherApps: true)';assert text.count(marker)==1
        text=text.replace(marker,marker+'\n      Task { @MainActor in do { try await windowExitCheck(self.host) } catch { print(error); exit(1) } }')
        marker='func applicationWillTerminate(_ notification: Notification) { NativeWindows.shutdown() }';assert marker in text
        text=text.replace(marker,'func applicationWillTerminate(_ notification: Notification) { FileHandle.standardError.write(Data("WINDOW EXIT applicationWillTerminate\\n".utf8)); NativeWindows.shutdown() }')
        main.write_text(text)
        result=subprocess.run([sys.executable,str(ROOT/'scripts/build.py'),'macos',str(target)],capture_output=True,text=True)
        (output/'window-exit-build.log').write_text(result.stdout+result.stderr);(output/'window-exit-build-terminal.json').write_text(json.dumps({'returncode':result.returncode}))
        if result.returncode:raise SystemExit(result.returncode)
        if fixture.exists():shutil.rmtree(fixture)
        shutil.copytree(target/'build/Eidos.app',fixture)
if args.build_only:raise SystemExit(0)
executable=str(fixture/'Contents/MacOS/Eidos')
def owned():
    rows=subprocess.check_output(['ps','-axo','pid=,comm='],text=True).splitlines()
    return [int(parts[0]) for row in rows if len(parts:=row.strip().split(None,1))==2 and parts[1]==executable]
assert not owned(),'Owned fixture already running'
run=output/('window-exit-'+str(time.time_ns()));run.mkdir();log=run/'runtime.log';ready=run/'observer-ready'
receipt={'started':time.time()};launch=None;queue=select.kqueue()
try:
    launch=subprocess.Popen(['/usr/bin/open','-n','-W','--stdout',str(log),'--stderr',str(log),str(fixture),'--args','--observer-ready',str(ready)])
    deadline=time.monotonic()+8;pid=None
    while time.monotonic()<deadline:
        matches=owned()
        if len(matches)==1:pid=matches[0];break
        if launch.poll() is not None:break
        time.sleep(.05)
    assert pid is not None,'Owned LaunchServices process did not appear'
    receipt['pid']=pid
    # Public Darwin sys/event.h NOTE_EXITSTATUS; same-user exact process only.
    queue.control([select.kevent(pid,filter=select.KQ_FILTER_PROC,flags=select.KQ_EV_ADD|select.KQ_EV_ENABLE,fflags=select.KQ_NOTE_EXIT|0x04000000)],0,0)
    ready.write_text('observer installed\n')
    events=queue.control(None,1,30);assert events,'No owned native process exit'
    receipt['native_wait_status']=events[0].data;receipt['native_exit']=os.waitstatus_to_exitcode(events[0].data)
    receipt['launch_exit']=launch.wait(timeout=5)
    text=log.read_text();receipt['markers']={value:value in text for value in ['WINDOW EXIT child survived opener','WINDOW EXIT final close requested','WINDOW EXIT applicationWillTerminate']}
    assert receipt['native_exit']==0 and receipt['launch_exit']==0 and all(receipt['markers'].values()) and 'WINDOW EXIT FAIL' not in text
    receipt['passed']=True
except Exception as error:
    receipt['passed']=False;receipt['failure']=str(error)
finally:
    queue.close()
    for pid in owned():os.kill(pid,signal.SIGTERM)
    if launch is not None:
        try:launch.wait(timeout=5)
        except subprocess.TimeoutExpired:launch.terminate();launch.wait(timeout=5)
    receipt['retirement']=[]
    for _ in range(2):
        time.sleep(.5);receipt['retirement'].append({'time':time.time(),'owned_pids':owned()})
    receipt['ended']=time.time();(run/'terminal.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt,indent=2))
raise SystemExit(0 if receipt.get('passed') and all(not row['owned_pids'] for row in receipt['retirement']) else 1)
