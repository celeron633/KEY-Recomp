# SPDX-License-Identifier: GPL-3.0-only
"""Jump to a stage position or inspect a captured GX frame by native pixel."""
import argparse
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
GAME = ROOT / "build/rk5/key_recomp.exe"
# Stage, initial world XY, native EFB pixel XY.
PRESETS = {
    "pole": (1, (460, 32), (219, 230)),
    "bell": (1, (484, 32), (368, 231)),
}


def candidates(report, pixel):
    header, *draws = report.split("\ndraw ")
    fields = header.split()
    if fields[::2] != ["xfb", "width", "height"] or len(fields) != 6:
        raise ValueError("Invalid GX probe header")
    width, height = int(fields[3]), int(fields[5])
    x, y = pixel
    if not (0 <= x < width and 0 <= y < height):
        raise ValueError(f"Pixel outside {width} x {height}")
    for draw in draws:
        left, top, right, bottom = map(float, draw.split("\n", 1)[0].split()[1:5])
        if left <= x + 0.5 <= right and top <= y + 0.5 <= bottom:
            yield "draw " + draw.rstrip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("preset", nargs="?", choices=sorted(PRESETS))
    parser.add_argument("--stage", type=int, choices=range(43), metavar="ID")
    parser.add_argument("--pos", type=float, nargs=2, metavar=("X", "Y"))
    parser.add_argument("--pixel", type=int, nargs=2, metavar=("X", "Y"))
    parser.add_argument("--frames", type=int, help="capture XFB number (default 1000)")
    parser.add_argument("--window", action="store_true", help="play from this position without capturing")
    parser.add_argument("--read", type=Path, metavar="DIR", help="inspect an existing capture offline")
    parser.add_argument("--full", action="store_true", help="show all recorded state for matching packets")
    parser.add_argument("--sync-copies", action="store_true")
    parser.add_argument("--test-profile", action="store_true")
    args = parser.parse_args()
    if args.preset and (args.stage is not None or args.pos):
        parser.error("choose a preset or a custom --stage")
    stage, position, default_pixel = PRESETS.get(args.preset, (args.stage, args.pos, None))
    pixel = args.pixel or default_pixel
    if args.read:
        if (stage is not None or position or args.frames is not None or args.window
                or args.sync_copies or args.test_profile or not pixel):
            parser.error("--read requires --pixel and accepts only --full in addition")
        directory = args.read
    else:
        if stage is None:
            parser.error("choose a preset or --stage")
        cmd = [str(GAME), "--stage", str(stage)]
        if position:
            cmd.extend(["--stage-pos", *map(str, position)])
        if args.sync_copies:
            cmd.append("--sync-copies")
        if args.test_profile:
            cmd.append("--test-profile")
        if args.window:
            if args.frames is not None or args.pixel or args.full:
                parser.error("--window does not capture a frame")
            return subprocess.run(cmd, cwd=ROOT).returncode
        if args.frames is not None and not 1 <= args.frames <= 0xFFFFFFFF:
            parser.error("invalid --frames count")
        if pixel and not (0 <= pixel[0] < 640 and 0 <= pixel[1] < 480):
            parser.error("pixel outside 640 x 480")
        cmd.extend(["--frames", str(args.frames or 1000), "--gx-probe", "--mute"])
        result = subprocess.run(cmd, cwd=ROOT, stdout=subprocess.PIPE, text=True, errors="replace")
        print(result.stdout, end="")
        if result.returncode:
            return result.returncode
        match = re.search(r"^\[gx-probe\] (captures/gx-probe-\d+)$", result.stdout, re.M)
        if not match:
            raise ValueError("No GX capture reported. Rebuild with the game preset.")
        directory = ROOT / match[1]
    print(directory / "frame.bmp")
    if pixel:
        report = (directory / "draws.txt").read_text(encoding="utf-8")
        matches = list(candidates(report, pixel))
        print(f"{len(matches)} bounding boxes at {tuple(pixel)} in submission order")
        for draw in matches:
            raster = re.findall(r"^tev\[\d+\].*? raster=(\d+)", draw, re.M)
            print(draw if args.full else draw.splitlines()[0] + " raster=" + ",".join(raster))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as error:
        sys.exit(str(error))
