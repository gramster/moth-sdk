#!/usr/bin/env python3
"""Verify Play RT/Play+ FT81x ID and one LPSPI3 command-list swap."""
import argparse
import os
import struct
import subprocess
import time
from pathlib import Path

from check_board_probes import check


def capture(qemu: Path, image: Path, machine: str, out_dir: Path) -> None:
    prefix = out_dir / machine
    snapshot = Path(f"{prefix}.latest.peve")
    snapshot.unlink(missing_ok=True)
    env = os.environ.copy()
    env["PLAY_EVE_SNAPSHOT"] = str(prefix)
    env["PLAY_EVE_SNAPSHOT_LATEST"] = "1"
    cmd = [str(qemu), "-M", machine, "-display", "none", "-serial", "none",
           "-monitor", "none", "-kernel", str(image)]
    with (out_dir / f"{machine}.stderr").open("w") as log:
        proc = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL,
                                stderr=log)
        try:
            deadline = time.monotonic() + 4
            while time.monotonic() < deadline and proc.poll() is None:
                if snapshot.exists():
                    data = snapshot.read_bytes()
                    if len(data) != 12 + 1024 * 1024 + 8192:
                        time.sleep(0.02)
                        continue
                    if data[:8] != b"PEVE0001":
                        raise RuntimeError(f"{machine}: bad EVE snapshot header")
                    dl_size = struct.unpack_from("<I", data, 8)[0]
                    words = struct.unpack_from("<III", data, 12 + 1024 * 1024)
                    if dl_size != 12 or words != (0x02306090, 0x26000007, 0):
                        raise RuntimeError(
                            f"{machine}: display list {dl_size}, {words!r}")
                    print(f"{machine}: FT81x display-list swap captured")
                    return
                time.sleep(0.05)
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=2)
    raise RuntimeError(f"{machine}: no EVE display swap captured")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", type=Path, required=True)
    parser.add_argument("--images", type=Path, default=Path("build/eve-probes"))
    args = parser.parse_args()
    qemu = args.qemu.resolve()
    out_dir = args.images / "captures"
    out_dir.mkdir(parents=True, exist_ok=True)
    for machine, suffix, board_id, origin in (
            ("play-rt", "rt", 2, 0x60020000),
            ("play-plus", "plus", 3, 0x60030000)):
        image = (args.images / f"probe-{suffix}.bin").resolve()
        check(qemu, machine, image, board_id, origin, 0x45564521)
        capture(qemu, image, machine, out_dir)


if __name__ == "__main__":
    main()
