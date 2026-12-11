#!/usr/bin/env python3
"""Check RT/Play+ LPSPI4 DMA completion and stock-format frame bytes."""
import argparse
import os
import subprocess
import time
from pathlib import Path

from check_board_probes import check


def expected_wire() -> bytes:
    wire = bytearray(b"\x3f" * (161 * 48))
    for component, value in enumerate((40, 80, 20)):
        for bit in range(8):
            if value & (0x80 >> bit):
                wire[159 * 48 + component * 16 + bit + 1] = 0x07
    return bytes(wire)


def capture(qemu: Path, image: Path, machine: str, out_dir: Path) -> None:
    prefix = out_dir / machine
    raw = Path(f"{prefix}.active.pwire")
    decoded = Path(f"{prefix}.latest.pled")
    raw.unlink(missing_ok=True)
    decoded.unlink(missing_ok=True)
    env = os.environ.copy()
    env["PLAY_EVE_SNAPSHOT"] = str(prefix)
    env["PLAY_LED_RAW"] = "1"
    cmd = [str(qemu), "-M", machine, "-display", "none", "-serial", "none",
           "-monitor", "none", "-kernel", str(image)]
    with (out_dir / f"{machine}.stderr").open("w") as log:
        proc = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL,
                                stderr=log)
        try:
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline and proc.poll() is None:
                if raw.exists() and decoded.exists():
                    wire = raw.read_bytes()
                    pixels = decoded.read_bytes()
                    if wire != expected_wire():
                        raise RuntimeError(f"{machine}: LED DMA wire bytes differ")
                    expected_pixels = bytearray(322 * 3)
                    expected_pixels[159 * 6:159 * 6 + 6] = bytes(
                        (40, 80, 20, 40, 80, 20))
                    if (pixels[:8] != b"PLED0001" or
                            pixels[8:] != expected_pixels):
                        raise RuntimeError(f"{machine}: decoded LED colors differ")
                    print(f"{machine}: 7728-byte LPSPI4 LED frame captured")
                    return
                time.sleep(0.05)
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=2)
    raise RuntimeError(f"{machine}: no LED DMA frame captured")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", type=Path, required=True)
    parser.add_argument("--images", type=Path, default=Path("build/led-probes"))
    args = parser.parse_args()
    qemu = args.qemu.resolve()
    out_dir = args.images / "captures"
    out_dir.mkdir(parents=True, exist_ok=True)
    for machine, suffix, board_id, origin in (
            ("play-rt", "rt", 2, 0x60020000),
            ("play-plus", "plus", 3, 0x60030000)):
        image = (args.images / f"probe-{suffix}.bin").resolve()
        check(qemu, machine, image, board_id, origin, 0x4c454421)
        capture(qemu, image, machine, out_dir)


if __name__ == "__main__":
    main()
