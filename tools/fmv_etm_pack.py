#!/usr/bin/env python3
"""Converts NFSU2's MOVIES/*.vp6 to .etm, the movies the Old 3DS edition plays.

An Old 3DS has no video decoder, and VP6 takes its CPU several times too long. An .etm
picture is ETC1, the GPU's own block format: the GPU does the decoding, and the CPU only
copies the 4x4 blocks that changed since the last picture. The New 3DS plays the .mvd
files instead (fmv_mvd_pack.py).

The picture is the box the movie is drawn in on the top screen, 400x240 or 400x216
(pic_h()), so it is shown pixel for pixel.

The work is etmenc's (tools/src/etmenc.c); this feeds it ffmpeg's pictures, several movies
at a time.

File, little-endian:
    "ETM1", u16 width, u16 height, u32 frames, u32 fps num, u32 fps den,
    u32 largest frame in bytes, u32 offset of the key table, u32 keys
    frames, each: u32 size of the rest, u8 1 for a whole picture, 3 bytes 0,
                  a change map of a byte per 8x8 tile (bits 0-3, its four blocks),
                  padded to 8 bytes, then 8 bytes per changed block
    key table: u32 frame, u32 offset, of every whole picture
Tiles run left to right, top to bottom, and blocks inside one in the texture's own order.

Usage:
    python tools/fmv_etm_pack.py --out <GameDir>/video --all
    python tools/fmv_etm_pack.py --out <GameDir>/video --names ealogo Scene01
"""
import argparse
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor, as_completed

import toolbin
from fmv_mvd_pack import BOOT_MOVIES, DEFAULT_SRC, PIC_W, pic_h, probe, shown


def convert(name, src, dst):
    """Makes one movie and returns the line to print."""
    _, _, _, num, den, said = probe(src)
    w, h = PIC_W, pic_h(name)
    with tempfile.TemporaryFile() as log:
        ff = subprocess.Popen(
            [toolbin.find("ffmpeg") or "ffmpeg", "-v", "error", "-i", src, "-an", "-vf",
             "scale=%d:%d:flags=lanczos" % (w, h), "-fps_mode", "passthrough", "-pix_fmt", "rgb24",
             "-f", "rawvideo", "-"], stdout=subprocess.PIPE, stderr=log)
        enc = subprocess.run([toolbin.find("etmenc") or "etmenc", str(w), str(h), str(num), str(den),
                              dst + ".new"], stdin=ff.stdout, capture_output=True, text=True)
        ff.stdout.close()
        if ff.wait() or enc.returncode:
            log.seek(0)
            raise RuntimeError("%s: %s%s" % (name, log.read().decode("utf-8", "replace"), enc.stderr))
    os.replace(dst + ".new", dst)
    frames = int(enc.stdout.split()[0])
    if frames != said:
        print("warning: %s: the .vp6 header says %d frames but ffmpeg decoded %d"
              % (name, said, frames), file=sys.stderr)
    size = os.path.getsize(dst) / 1e6
    return "%-12s %dx%d -> %s  %.1f MB, %.2f MB/s, %s" % (
        name, w, h, shown(dst), size, size / (frames * den / num), enc.stdout.strip())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default=DEFAULT_SRC, help="folder holding the real *.vp6")
    ap.add_argument("--out", required=True, help="<GameDir>/video")
    ap.add_argument("--names", nargs="*", help="movie names (no extension); default: boot movies")
    ap.add_argument("--all", action="store_true", help="every .vp6 in --src")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) * 3 // 4))
    a = ap.parse_args()

    files = {os.path.splitext(f)[0].lower(): os.path.join(a.src, f) for f in os.listdir(a.src)
             if f.lower().endswith(".vp6")}
    names = [k for k in files if k != "blank"] if a.all else [n.lower() for n in (a.names or BOOT_MOVIES)]
    for n in names:
        if n not in files:
            raise SystemExit("no %s.vp6 in %s" % (n, a.src))
    # The longest first, so that none is left running alone at the end.
    names.sort(key=lambda n: -os.path.getsize(files[n]))
    os.makedirs(a.out, exist_ok=True)
    with ThreadPoolExecutor(a.jobs) as pool:
        jobs = [pool.submit(convert, n, files[n], os.path.join(
            a.out, ("FMVOpening" if n == "fmvopening" else n) + ".etm")) for n in names]
        try:
            for j in as_completed(jobs):
                print(j.result(), flush=True)
        except (RuntimeError, OSError) as e:
            pool.shutdown(cancel_futures=True)
            raise SystemExit(str(e))


if __name__ == "__main__":
    main()
