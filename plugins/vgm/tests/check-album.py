#!/usr/bin/env python3
"""Check an existing VGM album without distributing music fixtures."""
import argparse
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("helper", type=Path)
parser.add_argument("album", type=Path)
parser.add_argument("--rom", default="")
args = parser.parse_args()
files = sorted(p for p in args.album.iterdir() if p.suffix.lower() in {".vgm", ".vgz"})
if not files:
    parser.error("No VGM/VGZ files found")
helper = args.helper.resolve()
failed = 0
for path in files:
    parameters = [str(path.resolve()), "1", args.rom, "0"]
    try:
        info = subprocess.check_output([helper, "info", *parameters], timeout=10)
        duration, loop, rate = map(int, info.split(b"\n", 3)[:3])
        if not (duration > 0 and rate > 0):
            raise ValueError("Invalid metadata")
        with subprocess.Popen([helper, "play", *parameters], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL) as process:
            pcm = process.stdout.read(min(rate * 4 * 10, duration * rate * 4 // 1000))
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=10)
        if not pcm or not any(pcm):
            raise ValueError("No nonzero PCM")
        print(f"OK {path.name}: {duration} ms (loop: {loop} ms)")
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        failed += 1
        print(f"FAIL {path.name}: {error}", file=sys.stderr)
print(f"{len(files)-failed}/{len(files)} passed")
sys.exit(bool(failed))
