import argparse,os,subprocess,shlex
from pathlib import Path
parser=argparse.ArgumentParser(description="Instrument the historical 8aa2dfa GTK resize workload")
parser.add_argument('--repository',type=Path,required=True)
parser.add_argument('--generated',type=Path,default=Path('/tmp/eidos-bench-final'))
parser.add_argument('--target-dir',type=Path,default=Path('/tmp/eidos-rust-target'))
parser.add_argument('--output',type=Path,default=Path('/tmp/eidos-gtk-diagnostic'))
args=parser.parse_args()
r=args.repository.resolve();generated=args.generated.resolve();args.output.mkdir(parents=True,exist_ok=True)
revision='8aa2dfa87a0cba5f5c9911721b235ed258b15fbb'
def original(path):
    return subprocess.check_output(['git','-C',str(r),'show',revision+':'+path],text=True)
p=generated/'main.c'
s=p.read_text()
assert s == original('backends/linux/main.c'), 'Regenerate the Linux native-bench host from the recorded revision first'
s='#include <glib.h>\nstatic long long pm,pc,pn,pa,pu,mc,lc;\n'+s
s=s.replace('EidosHost *h = context;\n  GtkWidget *widget', 'gint64 mt=g_get_monotonic_time();mc++;\n  EidosHost *h = context;\n  GtkWidget *widget',1).replace('return (EidosUiSize){w, v};','pm+=g_get_monotonic_time()-mt;return (EidosUiSize){w, v};',1)
s=s.replace('check(h, eidos_ui_layout(h->app, width, height, measure, h, &frames));','gint64 ct=g_get_monotonic_time();lc++;check(h, eidos_ui_layout(h->app, width, height, measure, h, &frames));pc+=g_get_monotonic_time()-ct;gint64 nt=g_get_monotonic_time();')
s=s.replace('if (!h->settling)\n    schedule(h);','pn+=g_get_monotonic_time()-nt;\n  if (!h->settling)\n    schedule(h);',1)
s=s.replace('check(h, eidos_ui_updates(h->app, &batch));','gint64 ut=g_get_monotonic_time();check(h, eidos_ui_updates(h->app, &batch));pu+=g_get_monotonic_time()-ut;')
s=s.replace('for (size_t i = 0; i < batch.len; i++) {','gint64 at=g_get_monotonic_time();for (size_t i = 0; i < batch.len; i++) {',1).replace('    layout(h);\n    h->applying = 0;','    pa+=g_get_monotonic_time()-at;layout(h);\n    h->applying = 0;',1)
(generated/'profile-main.c').write_text(s)
s=original('benchmarks/native/linux/eidos.c')
s=s.replace('for (unsigned c = 0; c < 3; c++)','for (unsigned c = 2; c < 3; c++)',1).replace('for (unsigned op = 0; op < 4; op++)','for (unsigned op = 3; op < 4; op++)',1)
s=s[:s.index('  printf("],\\"drawing\\":[')]+'return 0; }\n'
s=s.replace('uint64_t start = now();','if(i==20)pm=pc=pn=pa=pu=mc=lc=0;uint64_t start = now();',1).replace('values(samples);','fprintf(stderr,"200 resize samples us: bridge=%lld native_measure=%lld native_layout=%lld command_apply=%lld updates=%lld measure_calls=%lld layout_calls=%lld\\n",pc,pm,pn,pa,pu,mc,lc);values(samples);',1)
Path('/tmp/eidos-instrument.c').write_text(s)
f=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','gtk4'],text=True))
subprocess.run(['cc','-O2','-std=c11','-D_POSIX_C_SOURCE=200809L','-Wno-deprecated-declarations',f'-DEIDOS_LINUX_MAIN="{generated / "profile-main.c"}"','-I'+str(generated),'-I'+str(r/'include'),'-I'+str(r/'benchmarks/native/linux'),'/tmp/eidos-instrument.c',str(args.target_dir/'aarch64-unknown-linux-gnu/release/libeidos_native_bench.a'),*f,'-ldl','-lpthread','-lm','-o','/tmp/eidos-instrument'],check=True)
runtime=f'/run/user/{os.getuid()}'
os.environ.setdefault('XDG_RUNTIME_DIR',runtime)
os.environ.setdefault('WAYLAND_DISPLAY','wayland-0')
os.environ.setdefault('DBUS_SESSION_BUS_ADDRESS',f'unix:path={runtime}/bus')
with open(args.output/'linux-instrument-raw.txt','w') as out,open(args.output/'linux-instrument-summary.txt','w') as err:subprocess.run(['/tmp/eidos-instrument'],stdout=out,stderr=err,check=True)
