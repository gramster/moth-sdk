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
    cmd = [str(qemu), "-M", machine, "-d", "unimp", "-display", "none", "-serial", "none",
           "-monitor", "none", "-kernel", str(image)]
    with (out_dir / f"{machine}.stderr").open("w") as log:
        proc = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL,
                                stderr=log)
        try:
            deadline = time.monotonic() + 4
            last_display = None
            while time.monotonic() < deadline and proc.poll() is None:
                if snapshot.exists():
                    data = snapshot.read_bytes()
                    if len(data) != 12 + 1024 * 1024 + 8192:
                        time.sleep(0.02)
                        continue
                    if data[:8] != b"PEVE0001":
                        raise RuntimeError(f"{machine}: bad EVE snapshot header")
                    dl_size = struct.unpack_from("<I", data, 8)[0]
                    words = struct.unpack_from("<IIIIIIIII", data, 12 + 1024 * 1024)
                    expected = (0x02112233, 0x26000007, 0x04ffffff,
                                0x04ff0000, 0x1f000009, 0x40080020,
                                0x40f00280, 0x21000000, 0)
                    if dl_size != 36 or words != expected:
                        # The RAM_CMD and text pages swap before this UI page.
                        last_display = (dl_size, words)
                        time.sleep(0.02)
                        continue
                    print(f"{machine}: FT81x display-list swap captured")
                    return
                time.sleep(0.05)
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=2)
    raise RuntimeError(f"{machine}: expected UI display list not captured; "
                       f"last display {last_display!r}")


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
