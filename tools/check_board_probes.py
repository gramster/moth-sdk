#!/usr/bin/env python3
"""Boot RT/Play+ reset probes in PlayEmu and inspect their DTCM markers."""
import argparse
import json
import re
import subprocess
import time
from pathlib import Path


def reply(proc, command):
    proc.stdin.write(json.dumps(command) + "\n")
    proc.stdin.flush()
    while True:
        line = proc.stdout.readline()
        if not line:
            raise RuntimeError("QEMU closed QMP before replying")
        msg = json.loads(line)
        if "error" in msg:
            raise RuntimeError(str(msg["error"]))
        if "return" in msg:
            return msg["return"]


def check(qemu, machine, image, board_id, app_origin, extra=None):
    cmd = [str(qemu), "-M", machine, "-display", "none", "-serial", "none",
           "-monitor", "none", "-qmp", "stdio", "-kernel", str(image)]
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True)
    try:
        greeting = proc.stdout.readline()
        if not greeting or "QMP" not in json.loads(greeting):
            raise RuntimeError(f"{machine}: no QMP greeting")
        reply(proc, {"execute": "qmp_capabilities"})
        deadline = time.monotonic() + 3
        last_extra = None
        while time.monotonic() < deadline:
            result = reply(proc, {"execute": "human-monitor-command",
                                  "arguments": {"command-line":
                                                "xp /5wx 0x20000000" if extra is not None else
                                                "xp /4wx 0x20000000"}})
            words = re.findall(r"0x[0-9a-fA-F]{8}", result)
            if len(words) >= 4 and int(words[0], 16) == 0x4D4F5448:
                actual = [int(x, 16) for x in words[:4]]
                expected = [0x4D4F5448, board_id, app_origin, 0x80000000]
                if actual != expected:
                    raise RuntimeError(f"{machine}: {actual!r} != {expected!r}")
                if extra is not None:
                    last_extra = int(words[4], 16) if len(words) >= 5 else None
                    if last_extra != extra:
                        time.sleep(0.05)
                        continue
                print(f"{machine}: reset executed at 0x{app_origin:08x}; "
                      f"board marker {board_id} in DTCM")
                return
            time.sleep(0.05)
        if extra is None:
            raise RuntimeError(f"{machine}: reset probe did not write its marker")
        raise RuntimeError(f"{machine}: expected extra marker {extra}, "
                           f"last observed {last_extra}")
    finally:
        proc.terminate()
        proc.wait(timeout=3)
        proc.stdin.close()
        proc.stdout.close()
        proc.stderr.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qemu", type=Path, required=True)
    parser.add_argument("--images", type=Path, default=Path("build"))
    parser.add_argument("--extra", type=int, help="expected fifth marker word")
    args = parser.parse_args()
    for machine, suffix, board_id, origin in (
            ("play-rt", "rt", 2, 0x60020000),
            ("play-plus", "plus", 3, 0x60030000)):
        check(args.qemu.resolve(), machine,
              (args.images / f"probe-{suffix}.bin").resolve(), board_id, origin,
              args.extra)


if __name__ == "__main__":
    main()
