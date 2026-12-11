#!/usr/bin/env python3
"""Exercise USB1 enumeration and MIDI IN with PlayEmu's USB host model."""
import argparse
import json
import os
import re
import socket
import subprocess
import time
from pathlib import Path


def qmp(proc, command):
    proc.stdin.write(json.dumps(command) + "\n")
    proc.stdin.flush()
    while True:
        msg = json.loads(proc.stdout.readline())
        if "error" in msg:
            raise RuntimeError(msg["error"])
        if "return" in msg:
            return msg["return"]


def check(qemu, machine, image):
    socket_path = Path(f"build/usb-probes/{machine}.sock").resolve()
    socket_path.unlink(missing_ok=True)
    command = [str(qemu), "-M", machine, "-display", "none",
               "-chardev", f"socket,id=midi,path={socket_path},server=on,wait=off",
               "-serial", "null", "-serial", "chardev:midi", "-monitor", "none",
               "-qmp", "stdio", "-kernel", str(image)]
    env = dict(os.environ, PLAY_USB_TRACE="1")
    proc = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True, env=env)
    midi_socket = None
    try:
        if "QMP" not in json.loads(proc.stdout.readline()):
            raise RuntimeError("QMP greeting missing")
        qmp(proc, {"execute": "qmp_capabilities"})
        deadline = time.monotonic() + 5
        last = None
        injected = False
        while time.monotonic() < deadline:
            result = qmp(proc, {"execute": "human-monitor-command",
                                "arguments": {"command-line":
                                              "xp /7wx 0x20000000"}})
            words = re.findall(r"0x[0-9a-fA-F]{8}", result)
            if len(words) >= 7 and int(words[0], 16) == 0x4d4f5448:
                last = [int(x, 16) for x in words[:7]]
                if last[4] == 0x55534221:
                    if not injected:
                        midi_socket = socket.socket(socket.AF_UNIX)
                        midi_socket.connect(str(socket_path))
                        midi_socket.sendall(bytes((0x09, 0x90, 61, 101)))
                        injected = True
                    if last[6] == 0x4d494449 and last[5] == 0:
                        midi_socket.settimeout(1)
                        reply = midi_socket.recv(4)
                        if reply != bytes((0x09, 0x90, 60, 100)):
                            raise RuntimeError(f"{machine}: MIDI IN {reply!r}")
                        print(f"{machine}: USB1 enumerated, MIDI OUT/IN passed")
                        return
            time.sleep(0.05)
        raise RuntimeError(f"{machine}: USB probe marker {last!r}")
    finally:
        if midi_socket is not None:
            midi_socket.close()
        proc.terminate()
        _, stderr = proc.communicate(timeout=3)
        socket_path.unlink(missing_ok=True)
        if "host configured device" not in stderr:
            print(stderr[-4000:])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qemu", required=True, type=Path)
    args = parser.parse_args()
    for machine, suffix in (("play-rt", "rt"), ("play-plus", "plus")):
        check(args.qemu.resolve(), machine,
              Path(f"build/usb-probes/probe-{suffix}.bin").resolve())


if __name__ == "__main__":
    main()
