import json,os,shlex,shutil,subprocess
from pathlib import Path
r=Path('/media/psf/Home/Git/eidos');out=r/'build/linux-pool-measure';out.mkdir(exist_ok=True)
os.environ.update(XDG_RUNTIME_DIR='/run/user/1000',WAYLAND_DISPLAY='wayland-0',DBUS_SESSION_BUS_ADDRESS='unix:path=/run/user/1000/bus')
flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','gtk4'],text=True))
for mode in ['old','pool']:
 d=Path('/tmp/eidos-label-'+mode);d.mkdir(exist_ok=True)
 for p in (r/'backends/linux').iterdir():
  if p.is_file():shutil.copy2(p,d/p.name)
 source=(r/'backends/linux/main.c').read_text()
 if mode=='old':source=subprocess.check_output(['git','-C',str(r),'show','HEAD:backends/linux/main.c'],text=True)
 source=source.replace('  EidosHost *h = context;\n  GtkWidget *widget', '  gint64 mt=g_get_monotonic_time();\n  EidosHost *h = context;\n  GtkWidget *widget',1)
 source=source.replace('    gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL,\n                       width', '    gint64 ht=g_get_monotonic_time();mh+=ht-mt;\n    gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL,\n                       width',1)
 source=source.replace('  return (EidosUiSize){w, v};','  mm+=g_get_monotonic_time()-mt;mc++;return (EidosUiSize){w, v};',1)
 source=source.replace('  eidos_ui_destroy(h->app);','  fprintf(stderr,"measure total_us=%lld horizontal_us=%lld calls=%lld\\n",mm,mh,mc);mm=mh=mc=0;\n  eidos_ui_destroy(h->app);')
 source='#include <stdio.h>\nstatic long long mm,mh,mc;\n'+source
 (d/'main.c').write_text(source)
 bench=subprocess.check_output(['git','-C',str(r),'show','HEAD:benchmarks/native/linux/eidos.c'],text=True)
 bench=bench.replace('for (unsigned op = 0; op < 4; op++)','for (unsigned op = 0; op < 2; op++)',1)
 bench=bench[:bench.index('  printf("],\\"drawing\\":[')]+'printf("]}");return 0;}\n'
 (d/'bench.c').write_text(bench)
 subprocess.run(['cc','-O2','-std=c11','-D_POSIX_C_SOURCE=200809L','-Wno-deprecated-declarations',f'-DEIDOS_LINUX_MAIN="{d}/main.c"','-I'+str(d),'-I'+str(r/'include'),'-I'+str(r/'benchmarks/native/linux'),str(d/'bench.c'),'/tmp/eidos-rust-target/aarch64-unknown-linux-gnu/release/libeidos_native_bench.a',*flags,'-ldl','-lpthread','-lm','-o',str(d/'bench')],check=True)
for turn,mode in enumerate(['old','pool']):
 result=subprocess.run(['/tmp/eidos-label-'+mode+'/bench'],capture_output=True,text=True,check=True)
 print(result.stderr)
 data=json.loads(result.stdout)
 (out/(str(turn)+'-'+mode+'.json')).write_text(json.dumps(data))
 print(mode,[(x['records'],x['operation'],round(sorted(x['raw'])[189]/1e6,3)) for x in data['list']],flush=True)
