#!/usr/bin/env python3
"""Run per-app Android native CPU comparisons and collect their raw samples."""

from pathlib import Path
import argparse, json, os, shutil, subprocess, sys, tempfile, time

ROOT = Path(__file__).resolve().parents[3]
p = argparse.ArgumentParser()
p.add_argument("source", type=Path)
p.add_argument("serial")
p.add_argument("output", type=Path)
args = p.parse_args()
sys.path.insert(0, str(ROOT / "scripts"))
from benchmark_environment import environment

source = args.source.resolve()
config = json.loads((source / "eidos-build.json").read_text())
identifier = config["identifier"]
adb = str(Path(os.environ["ANDROID_HOME"]) / "platform-tools/adb")


def device(*command, **kwargs):
    return subprocess.run([adb, "-s", args.serial, *command], check=True, **kwargs)


normal = source / "build/Eidos.apk"
if not normal.exists():
    raise SystemExit("Build the normal app before comparison")
env = environment("android", args.serial, "Android Views/Canvas")
with tempfile.TemporaryDirectory(prefix="eidos-android-bench-") as directory:
    target = Path(directory) / "app"
    shutil.copytree(source, target, ignore=shutil.ignore_patterns("build"))
    for path in (ROOT / "backends/android").glob("*.java"):
        if path.name == "ApplicationNative.java": continue
        shutil.copy2(path, target / path.name)
    shutil.copy2(ROOT / "backends/android/bridge.c", target / "bridge.c")
    for name in ["NativeBaseline.java", "Comparison.java"]:
        shutil.copy2(Path(__file__).with_name(name), target / name)
    main = target / "EidosViewHost.java"
    text = main.read_text()
    methods = """
  View benchRoot() { return root; }
  View benchKind(int kind) { for(Node n:nodes.values())if(n.kind==kind)return n.view;throw new IllegalStateException("Missing kind"); }
  void benchFlush() { flush(); }
  void benchScroll(NativeVirtualList view,double offset) { for(java.util.Map.Entry<Integer,Node> e:nodes.entrySet())if(e.getValue().view==view){scroll(app,e.getKey(),offset,e.getValue().width,e.getValue().height);return;} }
  void benchReset() { applying=true;for(Node n:nodes.values())disconnect(n);nodes.clear();pendingScroll.clear();root.removeAllViews();clearWake(app,wakeHandle);destroy(app);app=create();wakeHandle=setWake(app);applying=false;flush(); }
"""
    text = text.replace("  private long app;", methods + "\n  private long app;")
    text = text.replace(
        "    root = new NativeContainer(this);",
        "    root = new NativeContainer(this);\n    root.post(() -> Comparison.run(this));",
    )
    main.write_text(text)
    with (target / "bridge.c").open("a") as output:
        output.write("""
extern int32_t eidos_bench_config(uint32_t,uint64_t);
extern int32_t eidos_bench_action(uint32_t,double);
JNIEXPORT jint JNICALL Java_dev_eidos_Comparison_config(JNIEnv *env,jclass cls,jint kind,jlong count){(void)env;(void)cls;return eidos_bench_config(kind,count);}
JNIEXPORT jint JNICALL Java_dev_eidos_Comparison_action(JNIEnv *env,jclass cls,jint op,jdouble value){(void)env;(void)cls;return eidos_bench_action(op,value);}
""")
    subprocess.run(
        [sys.executable, str(ROOT / "scripts/build.py"), "android", str(target)],
        check=True,
    )
    device("shell", "am", "force-stop", identifier)
    device("install", "-r", str(target / "build/Eidos.apk"), stdout=subprocess.DEVNULL)
    try:
        device(
            "shell",
            "rm",
            "-f",
            f"/sdcard/Android/data/{identifier}/files/native-comparison.json",
        )
        device(
            "shell",
            "am",
            "start",
            "-n",
            identifier + "/dev.eidos.EidosHost",
            stdout=subprocess.DEVNULL,
        )
        deadline = time.monotonic() + 600
        while time.monotonic() < deadline:
            result = subprocess.run(
                [
                    adb,
                    "-s",
                    args.serial,
                    "shell",
                    "cat",
                    f"/sdcard/Android/data/{identifier}/files/native-comparison.json",
                ],
                text=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL,
            )
            if result.returncode == 0:
                data = json.loads(result.stdout)
                break
            time.sleep(1)
        else:
            raise SystemExit(
                "Native comparison timed out; inspect app-scoped Android crash logs"
            )
    finally:
        device("shell", "am", "force-stop", identifier)
        device("install", "-r", str(normal), stdout=subprocess.DEVNULL)
    env["os"] = subprocess.check_output(
        [adb, "-s", args.serial, "shell", "getprop", "ro.build.version.release"],
        text=True,
    ).strip()
    env["device_name"] = subprocess.check_output(
        [adb, "-s", args.serial, "shell", "getprop", "ro.product.model"], text=True
    ).strip()
    env["architecture"] = subprocess.check_output(
        [adb, "-s", args.serial, "shell", "getprop", "ro.product.cpu.abi"], text=True
    ).strip()
    env["scale"] = data["baseline"]["density"]
    env["font_scale"] = data["baseline"]["scaled_density"] / data["baseline"]["density"]
    for name in ["baseline", "eidos"]:
        data[name]["environment"] = env
    data["platform"] = "android"
    data["device"] = args.serial
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(data, indent=2) + "\n")
    print(args.output)
