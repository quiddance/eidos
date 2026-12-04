import json,os,shlex,shutil,subprocess
from pathlib import Path
r=Path('/media/psf/Home/Git/eidos');out=r/'build/linux-pool-ab';out.mkdir(exist_ok=True)
os.environ.update(XDG_RUNTIME_DIR='/run/user/1000',WAYLAND_DISPLAY='wayland-0',DBUS_SESSION_BUS_ADDRESS='unix:path=/run/user/1000/bus')
flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','gtk4'],text=True))
for mode in ['pool']:
 d=Path('/tmp/eidos-label-'+mode);d.mkdir(exist_ok=True)
 for p in (r/'backends/linux').iterdir():
  if p.is_file():shutil.copy2(p,d/p.name)
 source=(r/'backends/linux/main.c').read_text()
 if mode=='old':source=subprocess.check_output(['git','-C',str(r),'show','HEAD:backends/linux/main.c'],text=True)
 source=source.replace('gboolean reused = FALSE;', 'gboolean reused = FALSE; pool_creates++;').replace('reused = TRUE;', 'reused = TRUE; pool_hits++;').replace('  label_pool_clear(&h->labels);', '  fprintf(stderr, \"pool hits %u / creates %u\\n\",pool_hits,pool_creates);pool_hits=pool_creates=0;label_pool_clear(&h->labels);')
 source='#include <stdio.h>\nstatic unsigned pool_hits,pool_creates;\n'+source
 (d/'main.c').write_text(source)
 bench=subprocess.check_output(['git','-C',str(r),'show','HEAD:benchmarks/native/linux/eidos.c'],text=True)
 bench=bench.replace('for (unsigned op = 0; op < 4; op++)','for (unsigned op = 0; op < 2; op++)',1)
 bench=bench[:bench.index('  printf("],\\"drawing\\":[')]+'printf("]}");return 0;}\n'
 (d/'bench.c').write_text(bench)
 subprocess.run(['cc','-O2','-std=c11','-D_POSIX_C_SOURCE=200809L','-Wno-deprecated-declarations',f'-DEIDOS_LINUX_MAIN="{d}/main.c"','-I'+str(d),'-I'+str(r/'include'),'-I'+str(r/'benchmarks/native/linux'),str(d/'bench.c'),'/tmp/eidos-rust-target/aarch64-unknown-linux-gnu/release/libeidos_native_bench.a',*flags,'-ldl','-lpthread','-lm','-o',str(d/'bench')],check=True)
for turn,mode in enumerate(['pool']):
 result=subprocess.run(['/tmp/eidos-label-'+mode+'/bench'],capture_output=True,text=True,check=True)
 print(result.stderr)
 data=json.loads(result.stdout)
 (out/(str(turn)+'-'+mode+'.json')).write_text(json.dumps(data))
 print(mode,[(x['records'],x['operation'],round(sorted(x['raw'])[189]/1e6,3)) for x in data['list']],flush=True)
