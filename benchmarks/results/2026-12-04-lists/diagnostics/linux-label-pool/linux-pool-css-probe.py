from pathlib import Path
import subprocess,shutil,os
r=Path('/media/psf/Home/Git/eidos');d=Path('/tmp/eidos-css-probe');d.mkdir(exist_ok=True)
paths=['backends/linux/main.c','benchmarks/native/linux/eidos.c','benchmarks/native/linux/environment.h','scripts/check-linux-drawing-native.c','scripts/check-linux-virtual-native.c']
for p in paths:
 q=d/p;q.parent.mkdir(parents=True,exist_ok=True);q.write_bytes(subprocess.check_output(['git','-C',str(r),'show','HEAD:'+p]))
subprocess.run(['patch','-p1','-d',str(d),'-i',str(r/'build/linux-pool-rejected/experiment.patch')],check=True,stdout=subprocess.DEVNULL)
for p in (r/'backends/linux').iterdir():
 if p.name!='main.c':shutil.copy2(p,d/'backends/linux'/p.name)
shutil.copy2(r/'build/linux-pool-rejected/labels.h',d/'backends/linux/labels.h')
shutil.copy2(r/'build/linux-pool-rejected/check-linux-label-pool.h',d/'scripts/check-linux-label-pool.h')
p=d/'backends/linux/main.c';s=p.read_text().replace('gtk_widget_queue_resize(n->widget);','GtkBorder resolved; gtk_style_context_get_padding(gtk_widget_get_style_context(n->widget), &resolved);');p.write_text(s)
p=d/'scripts/check-linux-label-pool.h';s=p.read_text().replace('gtk_widget_queue_resize(label);','GtkBorder resolved; gtk_style_context_get_padding(gtk_widget_get_style_context(label), &resolved);');p.write_text(s)
shutil.copy2('/tmp/eidos-virtual-records-d486831/eidos-build.json',d/'backends/linux/eidos-build.json')
shutil.copy2(r/'include/eidos_ui.h',d/'backends/linux/eidos_ui.h')
# Reuse existing driver, changing only source/fixture roots.
s=(r/'scripts/check-linux-virtual.py').read_text().replace("str(root / 'scripts/check-linux-virtual-native.c')", "'/tmp/eidos-css-probe/scripts/check-linux-virtual-native.c'")
p=r/'build/linux-css-driver.py';p.write_text(s)
os.environ['CARGO_TARGET_DIR']='/tmp/eidos-rust-target'
subprocess.run(['python3',str(p),str(d/'backends/linux')],check=True)
