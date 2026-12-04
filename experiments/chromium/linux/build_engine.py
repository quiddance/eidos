#!/usr/bin/env python3
"""Execute a reviewed overlay plan after acquiring the Chromium compiler slot."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import signal
import subprocess
import time


def verify(hashes):
    for name, expected in hashes.items():
        actual = hashlib.sha256(Path(name).read_bytes()).hexdigest()
        if actual != expected:
            raise RuntimeError(f"Protected input changed: {name}")


def build(plan_path):
    plan_path = plan_path.resolve()
    output = plan_path.parent
    plan = json.loads(plan_path.read_text())
    verify(plan["protected_sha256"])
    receipt = {"started": time.time(), "steps": [], "complete": False,
               "plan_sha256": hashlib.sha256(plan_path.read_bytes()).hexdigest(),
               "surface_verified": False}
    temporary = output / "tmp"
    temporary.mkdir(exist_ok=True)
    policy = ('(version 1) (allow default) (deny file-write*) '
              f'(allow file-write* (subpath {json.dumps(str(output))}) '
              '(literal "/dev/null"))')
    environment = dict(os.environ, TMPDIR=str(temporary))

    def save():
        (output / "terminal.json").write_text(json.dumps(receipt, indent=2) + "\n")

    try:
        for index, step in enumerate(plan["commands"]):
            command = step["argv"]
            # macOS ARG_MAX is smaller than Chromium's executable link inputs.
            if step["kind"] == "link":
                response = output / f"link-{index}.rsp"
                response.write_text("\n".join(shlex.quote(arg) for arg in command[1:]) + "\n")
                command = [command[0], "@" + str(response)]
            log_path = output / f"step-{index}.log"
            print(f"{index + 1}/{len(plan['commands'])}: {step['kind']} ({log_path})", flush=True)
            started = time.time()
            with log_path.open("w") as log:
                process = subprocess.Popen(["/usr/bin/sandbox-exec", "-p", policy, *command],
                    cwd=plan["cwd"], stdout=log, stderr=subprocess.STDOUT,
                    env=environment, start_new_session=True)
                record = {"kind": step["kind"], "pid": process.pid,
                          "pgid": os.getpgid(process.pid), "started": started,
                          "log": str(log_path)}
                receipt["steps"].append(record)
                save()
                try:
                    process.wait(timeout=1800)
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
                    record.update(returncode=process.returncode, terminal=time.time(),
                                  seconds=time.time() - started)
                    save()
            if process.returncode:
                raise RuntimeError(f"Build failed; see {log_path}")
        receipt["complete"] = True
    finally:
        receipt["terminal"] = time.time()
        try:
            verify(plan["protected_sha256"])
            receipt["protected_inputs_unchanged"] = True
        except BaseException:
            receipt["complete"] = False
            receipt["protected_inputs_unchanged"] = False
            raise
        finally:
            save()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    args = parser.parse_args()
    build(args.plan)
