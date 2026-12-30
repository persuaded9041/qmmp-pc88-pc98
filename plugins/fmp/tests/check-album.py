#!/usr/bin/env python3
"""Check an existing FMP album without distributing any music test fixtures."""
import argparse
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("helper", type=Path)
    parser.add_argument("album", type=Path)
    parser.add_argument("--rom", default="", help="Optional OPNA rhythm ROM directory")
    args = parser.parse_args()
    helper = args.helper.resolve()
    files = sorted(p for p in args.album.iterdir()
                   if p.suffix.lower() in {".opi", ".ovi", ".ozi", ".fmp"})
    if not files:
        parser.error("No FMP music files found")
    failed = []
    rate = 55467
    for path in files:
        try:
            base = [str(path.resolve()), "1", args.rom, "0"]
            info = subprocess.run([helper, "info", *base], capture_output=True,
                                  check=True, timeout=10)
            duration = int(info.stdout.splitlines()[0])
            if not 0 < duration <= 1800000:
                raise ValueError("Invalid duration")
            with subprocess.Popen([helper, "play", *base], stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE) as process:
                pcm = process.stdout.read(rate * 4 * 10)
                # End the test after the first ten seconds of decoded PCM.
                if process.poll() is None:
                    process.terminate()
                _, error = process.communicate(timeout=10)
            if not pcm or not any(pcm) or b"missing/invalid" in error:
                raise ValueError(error.decode("utf-8", "replace").strip() or "No audible PCM")
            print(f"OK {path.name}: {duration} ms")
        except (ValueError, OSError, subprocess.SubprocessError) as error:
            failed.append(path.name)
            print(f"FAIL {path.name}: {error}", file=sys.stderr)
    print(f"{len(files) - len(failed)}/{len(files)} passed")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
