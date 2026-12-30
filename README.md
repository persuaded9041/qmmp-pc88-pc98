# qmmp-pc88-pc98

Three independent input decoders for Qmmp 2.2–2.4 / Qt 6 on Linux
and Qmmp 2.4.3 x64 on Windows.

| Decoder | Files | Engine |
|---|---|---|
| PMD | `.m`, `.m2` | PMDWin / ymfm |
| FMP | `.opi`, `.ovi`, `.ozi`, `.fmp` | 98fmplayer |
| VGM | `.vgm`, `.vgz` (single-chip YM2203 or YM2608) | ymfm / libopna |

Native FM/SSG playback, sample banks where supported, stereo PCM, cached
seeking, native metadata and loop-aware five-second fades.

## Install

### Linux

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

### Windows

Download the Windows x64 ZIP from Releases for the official Qmmp 2.4.3
installer (Qt 6.11.3 / MinGW 13.1.0). Close Qmmp, extract the package and
merge its `bin` and `lib` directories into the Qmmp installation. Restart Qmmp
and enable the desired input decoders. No additional Qt DLLs are needed.

## YM2608 hardware percussion

For the original YM2608 hardware drums, place a legally obtained
`ym2608_adpcm_rom.bin` (8,192 bytes / 8 KiB) in a folder of your choice.
The ROM is not included. Hardware drums can be silent without it; FM/SSG
playback and other sample banks are separate. YM2203 has no rhythm ROM.

The shared default folder is:

- Linux: `~/.local/share/qmmp-pc88-pc98/rom/`
- Windows: `%LOCALAPPDATA%/qmmp-pc88-pc98/rom/`

Create the folder if needed and copy the ROM there. In Qmmp, open
**Settings → Plugins → Input**, select PMD, FMP or VGM, then open its settings.
Use **Browse...** to choose the folder containing the ROM (not the ROM file).
The dialog reports whether a file of the expected size is present.
Use the same folder for all three decoders, and restart playback after changing
the setting. Existing explicit settings and detected legacy ROM folders are
preserved. PMD also supports the original `2608_*.WAV` rhythm sample set.

Keep any external music-specific sample banks (PPS/PPC/P86/PVI/PZI) beside
the corresponding tracks; they are not replacements for the rhythm ROM.

## Playback and metadata

Each decoder has its own loop count. The default is one pass, with a
five-second fade tail only for looping tracks.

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
GitHub Actions builds and tests five Linux targets and Windows x64.
A matching `v<version>` tag publishes all six binary packages, the source
archive and SHA-256 checksums.

This project was developed with the assistance of ChatGPT (OpenAI) and tested and validated by its maintainer.

## License

GPL-2.0-only; see [third-party credits and licenses](vendor/README.md).
