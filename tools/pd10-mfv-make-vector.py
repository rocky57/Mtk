#!/usr/bin/env python3
"""Generate a small H.264 deblocking vector without vendor assets."""
import argparse
from pathlib import Path
import subprocess
import tempfile

FRAME_BYTES = 1536


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", *args], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory for the vector")
    args = parser.parse_args()
    if args.output.exists() or args.output.is_symlink():
        parser.error(f"{args.output} already exists")

    with tempfile.TemporaryDirectory(prefix="pd10-mfv-vector-") as tmp:
        work = Path(tmp)
        # Each luma macroblock is flat. The two edges expose the in-loop filter.
        y = bytes(92 + 8 * (x // 16 + y // 16) for y in range(32) for x in range(32))
        source = work / "source.i420"
        source.write_bytes(y + bytes([128]) * 512)
        clip = work / "input.h264"
        ffmpeg("-f", "rawvideo", "-pixel_format", "yuv420p", "-video_size", "32x32",
               "-framerate", "1", "-i", str(source), "-frames:v", "1", "-c:v",
               "libx264", "-threads", "1", "-profile:v", "baseline", "-qp", "32",
               "-g", "1", "-x264-params", "deblock=0,0", "-f", "h264", str(clip))
        frames = {}
        for name, options in (("ffmpeg-before.i420", ["-skip_loop_filter", "all"]),
                              ("ffmpeg-filtered.i420", [])):
            frame = work / name
            ffmpeg(*options, "-i", str(clip), "-frames:v", "1", "-pix_fmt",
                   "yuv420p", "-f", "rawvideo", str(frame))
            frames[name] = frame.read_bytes()
        before, filtered = frames.values()
        if len(before) != FRAME_BYTES or len(filtered) != FRAME_BYTES or before == filtered:
            parser.error("software reference did not produce visible deblocking at 32x32")

        args.output.mkdir()
        (args.output / "input.h264").write_bytes(clip.read_bytes())
        for name, frame in frames.items():
            (args.output / name).write_bytes(frame)
    changed = sum(a != b for a, b in zip(before, filtered))
    print(f"{args.output}: 32x32 baseline H.264, {changed} changed bytes in FFmpeg")


if __name__ == "__main__":
    main()
