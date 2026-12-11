#!/usr/bin/env python3
"""Check public USDHC1 SD read/write/sync on disposable emulated cards."""
import argparse
import json
import re
import subprocess
import time
from pathlib import Path

from check_board_probes import reply


def make_card(path):
    with path.open("wb") as card:
        card.seek(64 * 1024 * 1024 - 1)
        card.write(b"\0")
        card.seek(510)
        card.write(b"\x55\xaa")


def check(qemu, image, card, machine, board_id, origin, out_dir):
    cmd = [str(qemu), "-M", machine, "-d", "unimp,guest_errors", "-display", "none", "-serial", "none",
           "-monitor", "none", "-qmp", "stdio", "-kernel", str(image),
           "-drive", f"if=sd,format=raw,file={card},snapshot=on"]
    with (out_dir / f"{machine}.stderr").open("w") as log:
        proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=log, text=True)
        try:
            greeting = proc.stdout.readline()
            if not greeting or "QMP" not in json.loads(greeting):
                raise RuntimeError(f"{machine}: no QMP greeting")
            reply(proc, {"execute": "qmp_capabilities"})
            deadline = time.monotonic() + 7
            last = None
            while time.monotonic() < deadline:
                result = reply(proc, {"execute": "human-monitor-command",
                                      "arguments": {"command-line":
                                                    "xp /9wx 0x20000000"}})
                found = re.findall(r"0x[0-9a-fA-F]{8}", result)
                if len(found) >= 9:
                    words = [int(x, 16) for x in found[:9]]
                    last = words
                    if words[0] != 0x4d4f5448:
                        time.sleep(0.05)
                        continue
                    if words[:4] != [0x4d4f5448, board_id, origin, 0x80000000]:
                        raise RuntimeError(f"{machine}: board marker {words[:4]!r}")
                    if words[4] == 0x53442121:
                        print(f"{machine}: SDK SD CMD24/CMD25, abort, readback and sync passed")
                        return
                time.sleep(0.05)
            raise RuntimeError(f"{machine}: SD probe stopped at {last!r}")
        finally:
            proc.terminate()
            proc.wait(timeout=3)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", type=Path, required=True)
    parser.add_argument("--images", type=Path, default=Path("build/sd-probes"))
    args = parser.parse_args()
    out_dir = args.images / "captures"
    out_dir.mkdir(parents=True, exist_ok=True)
    card = (out_dir / "card.img").resolve()
    make_card(card)
    for machine, suffix, board_id, origin in (
            ("play-rt", "rt", 2, 0x60020000),
            ("play-plus", "plus", 3, 0x60030000)):
        check(args.qemu.resolve(), (args.images / f"probe-{suffix}.bin").resolve(),
              card, machine, board_id, origin, out_dir)


if __name__ == "__main__":
    main()
