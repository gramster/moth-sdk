#!/usr/bin/env python3
"""Check SDK DIN MIDI TX, interrupt-driven RX, and parsed CC on both M7 boards."""
import argparse
import os
import subprocess
import time
from pathlib import Path


def query(proc, command):
    proc.stdin.write(command + "\n")
    proc.stdin.flush()
    reply = proc.stdout.readline().strip()
    if not reply.startswith("OK"):
        raise RuntimeError(f"qtest {command}: {reply}")
    return int(reply.split()[1], 0)


def run(qemu, image, machine, board_id, origin, out_dir):
    pipe = out_dir / f"{machine}-midi"
    incoming, outgoing = Path(f"{pipe}.in"), Path(f"{pipe}.out")
    for path in (incoming, outgoing):
        path.unlink(missing_ok=True)
        os.mkfifo(path)
    in_fd = os.open(incoming, os.O_RDWR | os.O_NONBLOCK)
    out_fd = os.open(outgoing, os.O_RDWR | os.O_NONBLOCK)
    try:
        cmd = [str(qemu), "-M", machine, "-qtest", "stdio", "-nographic",
               "-monitor", "none", "-serial", f"pipe:{pipe}",
               "-kernel", str(image)]
        with (out_dir / f"{machine}.stderr").open("w") as log:
            proc = subprocess.Popen(cmd, stdin=subprocess.PIPE,
                                    stdout=subprocess.PIPE, stderr=log,
                                    text=True, bufsize=1)
            try:
                deadline = time.monotonic() + 5
                sent = b""
                while time.monotonic() < deadline and len(sent) < 3:
                    try:
                        sent += os.read(out_fd, 3 - len(sent))
                    except BlockingIOError:
                        time.sleep(0.01)
                if sent != b"\x90\x40\x7f":
                    debug = {hex(address): query(proc, f"readl {address:#x}")
                             for address in (0x20000000, 0x20000010,
                                             0x40190014, 0x40190018,
                                             0xe000ed08, 0x2000009c)}
                    raise RuntimeError(f"{machine}: MIDI TX {sent!r}; {debug}")
                os.write(in_fd, b"\xb0\x07\x64")
                deadline = time.monotonic() + 5
                while time.monotonic() < deadline:
                    if query(proc, "readl 0x20000010") == 0x4d494449:
                        break
                    time.sleep(0.01)
                else:
                    raise RuntimeError(f"{machine}: parsed CC marker missing")
                words = [query(proc, f"readl {0x20000000 + i * 4:#x}")
                         for i in range(7)]
                expected = [0x4d4f5448, board_id, origin, 0x80000000,
                            0x4d494449, 3, 3]
                if words != expected:
                    raise RuntimeError(f"{machine}: markers {words!r}")
            finally:
                proc.terminate()
                proc.wait(timeout=3)
    finally:
        os.close(in_fd)
        os.close(out_fd)
        incoming.unlink(missing_ok=True)
        outgoing.unlink(missing_ok=True)
    print(f"{machine}: SDK MIDI note TX and parsed CC RX passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", type=Path, required=True)
    parser.add_argument("--images", type=Path, default=Path("build/midi-probes"))
    args = parser.parse_args()
    out_dir = args.images / "captures"
    out_dir.mkdir(parents=True, exist_ok=True)
    for machine, suffix, board_id, origin in (
            ("play-rt", "rt", 2, 0x60020000),
            ("play-plus", "plus", 3, 0x60030000)):
        run(args.qemu.resolve(), (args.images / f"probe-{suffix}.bin").resolve(),
            machine, board_id, origin, out_dir)


if __name__ == "__main__":
    main()
