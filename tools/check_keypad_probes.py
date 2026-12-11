#!/usr/bin/env python3
"""Exercise both TCA8418 buses and ENC1 through SDK drivers on RT/Play+."""
import argparse
import json
import re
import subprocess
import time
from pathlib import Path

from check_board_probes import reply


def words(proc):
    result = reply(proc, {"execute": "human-monitor-command",
                          "arguments": {"command-line": "xp /8wx 0x20000000"}})
    return [int(w, 16) for w in re.findall(r"0x[0-9a-fA-F]{8}", result)]


def wait_word(proc, index, expected):
    deadline = time.monotonic() + 3
    while time.monotonic() < deadline:
        got = words(proc)
        if len(got) > index and got[index] == expected:
            return
        time.sleep(0.02)
    raise RuntimeError(f"mailbox[{index}]: expected {expected:#x}, got {got!r}")


def send_key(proc, down):
    reply(proc, {"execute": "input-send-event", "arguments": {"events": [
        {"type": "key", "data": {"key": {"type": "qcode", "data": "1"},
                                  "down": down}}]}})


def send_pad(proc, down):
    # Row 7, column 19 in the emulator panel; this pad is on LPI2C2.
    events = [{"type": "abs", "data": {"axis": axis,
                                      "value": round(value * 32767 / (extent - 1))}}
              for axis, value, extent in (("x", 1429, 1536), ("y", 1020, 1128))]
    events.append({"type": "btn", "data": {"button": "left", "down": down}})
    reply(proc, {"execute": "input-send-event", "arguments": {"events": events}})


def turn_encoder(proc, button):
    # Main encoder center in the headless emulator's 1536 x 1128 panel.
    events = [{"type": "abs", "data": {"axis": axis,
                                      "value": round(value * 32767 / (extent - 1))}}
              for axis, value, extent in (("x", 117, 1536), ("y", 410, 1128))]
    events.append({"type": "btn", "data": {"button": button, "down": True}})
    reply(proc, {"execute": "input-send-event", "arguments": {"events": events}})


def check(qemu, machine, image, board_id, origin):
    proc = subprocess.Popen([str(qemu), "-M", machine, "-display", "none",
                             "-serial", "none", "-monitor", "none",
                             "-qmp", "stdio", "-kernel", str(image)],
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True)
    try:
        greeting = json.loads(proc.stdout.readline())
        if "QMP" not in greeting:
            raise RuntimeError(f"{machine}: no QMP greeting")
        reply(proc, {"execute": "qmp_capabilities"})
        wait_word(proc, 4, 0xb9)
        wait_word(proc, 5, 0xb9)
        got = words(proc)
        if got[:4] != [0x4d4f5448, board_id, origin, 0x80000000]:
            raise RuntimeError(f"{machine}: wrong board marker: {got[:4]!r}")
        send_key(proc, True)
        wait_word(proc, 6, 0x8c80)
        send_key(proc, False)
        wait_word(proc, 6, 0x8c00)
        send_pad(proc, True)
        wait_word(proc, 6, 0x9f80)
        send_pad(proc, False)
        wait_word(proc, 6, 0x9f00)
        turn_encoder(proc, "wheel-up")
        wait_word(proc, 7, 1)
        turn_encoder(proc, "wheel-up")
        wait_word(proc, 7, 2)
        turn_encoder(proc, "wheel-down")
        wait_word(proc, 7, 1)
        print(f"{machine}: both keypad buses decoded left/right pad events; "
              "ENC1 decoded both rotation directions")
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
    args = parser.parse_args()
    for machine, suffix, board_id, origin in (
            ("play-rt", "rt", 2, 0x60020000),
            ("play-plus", "plus", 3, 0x60030000)):
        check(args.qemu.resolve(), machine,
              (args.images / f"keypad-probe-{suffix}.bin").resolve(),
              board_id, origin)


if __name__ == "__main__":
    main()
