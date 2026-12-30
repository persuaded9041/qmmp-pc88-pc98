# qmmp-pc88-pc98

Three independent input decoders for Qmmp 2.2–2.4 / Qt 6 on Linux.

| Decoder | Files | Engine |
|---|---|---|
| PMD | `.m`, `.m2` | PMDWin / ymfm |
| FMP | `.opi`, `.ovi`, `.ozi`, `.fmp` | 98fmplayer |
| VGM | `.vgm`, `.vgz` (single-chip YM2203 or YM2608) | ymfm / libopna |

Native FM/SSG playback, sample banks where supported, stereo PCM, cached
seeking, native metadata and loop-aware five-second fades.

## Install

Download the matching Linux x86_64 binary from Releases (Debian 13, Ubuntu
26.04/26.10, Fedora 45 or Arch Linux), or build from source with CMake 3.20+,
a C11/C++20 toolchain, matching Qmmp and Qt 6 development headers, zlib
development files and Python 3. Qmmp 2.3.3 headers are bundled.

On Debian/Ubuntu, source build dependencies:

```sh
sudo apt install build-essential cmake qt6-base-dev zlib1g-dev python3
```

From the extracted package:

```sh
bash install.sh --system
```

Close Qmmp before installation and restart afterward. The existing PMD, FMP
and VGM plugin files are replaced in place; settings and music are unchanged.
For an isolated installation, omit `--system` and launch
`~/.local/bin/qmmp-pc88-pc98`.

Enable the desired input decoders in Qmmp. VGM support is limited to the two
listed chips; retain Qmmp's general-purpose decoder for other VGM files.

## Playback and metadata

Each decoder has its own loop count and optional YM2608 rhythm ROM directory.
The default is one pass, with a five-second fade tail only for looping tracks.
Place legally obtained rhythm data in the configured directory and keep
external sample banks beside their music files. The original per-decoder ROM
directories and settings are preserved.

Optional album-local `metadata.json`:

```json
{
  "version": 1,
  "album": "Album name",
  "cover": "cover.jpg",
  "tracks": {
    "01 - Song.m2": {"title": "Song", "track": 1, "memo_en": "Translation"}
  }
}
```

Native Japanese comments are preserved; English translations appear separately.
Sources are never modified.

## Development

```sh
ctest --test-dir build --output-on-failure
bash scripts/package-release.sh ubuntu26.04
```

CMake options `ENABLE_PMD`, `ENABLE_FMP`, `ENABLE_VGM` control individual
decoders; `BUILD_QMMP_PLUGINS=OFF` builds renderer helpers only.
GitHub Actions tests five Linux targets and publishes all packages and checksums
on a matching `v<version>` tag.

This project was developed with the assistance of ChatGPT (OpenAI) and tested and validated by its maintainer.

## License

GPL-2.0-only; see [third-party credits and licenses](vendor/README.md).
