# qmmp-pc88-pc98

Input decoders for Qmmp 2.2–2.4 / Qt 6 on Linux and Qmmp 2.4.3 x64 on Windows.

| Decoder | Files | Engine |
|---|---|---|
| PMD | `.m`, `.m2` | PMDWin / ymfm |
| FMP | `.opi`, `.ovi`, `.ozi`, `.fmp` | 98fmplayer |
| VGM | `.vgm`, `.vgz` (single-chip YM2203 or YM2608) | ymfm / libopna |
| MSB | `.msb` (MBMUSic 1.02a) | MBMUSic / Unicorn / ymfm |

Stereo FM/SSG playback, sample banks where supported, cached seeking,
album metadata and loop-aware fades.

## Installation

### Linux

Download the matching x86_64 package from Releases (Debian 13, Ubuntu
26.04/26.10, Fedora 45 or Arch Linux), or build from source.

Source build dependencies on Debian/Ubuntu:

```sh
sudo apt install build-essential cmake qt6-base-dev zlib1g-dev python3
```

Source builds require matching Qmmp and Qt 6 development headers. Qmmp 2.3.3
headers are bundled. CMake fetches the pinned Unicorn source for MSB.

Extract the package, close Qmmp and run:

```sh
bash install.sh --system
```

Omit `--system` for an isolated installation, then launch
`~/.local/bin/qmmp-pc88-pc98`. Use `--without-msb` to skip MSB.

### Windows

Download the Windows x64 ZIP matching the official Qmmp 2.4.3 installer
(Qt 6.11.3 / MinGW 13.1.0). Close Qmmp and merge the package's `bin` and `lib`
folders into the Qmmp installation. No additional runtime is required.

Restart Qmmp and enable the desired input decoders. Retain the general-purpose
VGM decoder for chips other than YM2203 and YM2608.

## MBMUSic (MSB)

Supply the compatible `MBMUS.COM` driver (revision 1.02a). The decoder searches
beside each track, then its immediate subdirectories (starting with `driver/`),
then the **MBMUS.COM directory** in the MSB settings.

Default shared driver directory:

- Linux: `~/.local/share/qmmp-pc88-pc98/msb/`
- Windows: `%LOCALAPPDATA%/qmmp-pc88-pc98/msb/`

The driver is not included. Uncached tracks are prepared in the background;
their durations appear when played or reloaded. External PCM banks and other
driver revisions are not supported.

## YM2608 hardware percussion

For hardware drums in PMD, FMP, YM2608 VGM and MSB tracks, supply a legally
obtained `ym2608_adpcm_rom.bin` (8,192 bytes). The ROM is not included;
hardware drums are silent without it. YM2203 has no rhythm ROM.

Default shared ROM directory:

- Linux: `~/.local/share/qmmp-pc88-pc98/rom/`
- Windows: `%LOCALAPPDATA%/qmmp-pc88-pc98/rom/`

In **Settings → Plugins → Input**, open the decoder settings and use
**Browse...** to select the ROM directory. The dialog indicates whether the
ROM is present. PMD also supports the original `2608_*.WAV` rhythm samples.
Keep music-specific sample banks (PPS/PPC/P86/PVI/PZI) beside the tracks.

## Playback and metadata

Each decoder defaults to one pass, with a five-second fade tail for looping
tracks. Optional album-local `metadata.json`:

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
Sources are read-only.

VGM track details show the chip declared in the VGM header. A VGM
exported from MBMUSic can also display its source revision if the first
line of its embedded GD3 notes is, for example,
`MBMUSic driver revision: 1.06`.

## Development

```sh
ctest --test-dir build --output-on-failure
bash scripts/package-release.sh ubuntu26.04
```

Build options: `ENABLE_PMD`, `ENABLE_FMP`, `ENABLE_VGM`, `ENABLE_MSB`
(MSB requires VGM), and `BUILD_QMMP_PLUGINS`. Python is required only for
development tests. MSB statically links Unicorn 2.1.4 (x86).

GitHub Actions builds and tests five Linux targets and Windows x64.
A matching `v<version>` tag publishes binaries, source and checksums.

Developed with the assistance of ChatGPT (OpenAI) and tested by the maintainer.

## License

GPL-2.0-only; see [third-party credits and licenses](vendor/README.md).

### Optional native MBMUSic backend

Set `QMMP_MSB_NATIVE_SOURCE` to a local libmbmus source tree when
configuring the build. This selects native sequencing for the MBMUSic
module and omits the Unicorn capture helper. The regular build retains
its original backend.

Choose the original driver revision and OPN or OPNA in MBMUSic settings.
These settings are the defaults when a track has no playback profile.
An album's version-1 `metadata.json` can set `mbmus.revision` and
`mbmus.chip` at album level and override either field per track:

```json
{
  "version": 1,
  "mbmus": {"revision": "1.06", "chip": "opna"},
  "tracks": {"ESC01N.MSB": {"mbmus": {"chip": "opn"}}}
}
```

Track keys match the filename including its extension. Supported revisions
are `0.86`, `0.86a`, `1.01b`, `1.02a`, `1.03`, and `1.06`. Chip values are
`opn` and `opna`. Missing or unknown values inherit from the album or
the manual settings.

A track's `mbmus` object can also specify `"stop_after_irqs": 3914` to
replay a measured game-side stop. The count is in sound interrupts after
initialization, rather than seconds. Use a count measured for the chosen
revision and chip. The cache includes this count, and a stopped traversal
has no loop fade.

For an OPNA 0.86 arrangement, an optional `PCM.DAT` beside the MSB is
passed to libmbmus. The rhythm ROM setting still controls the built-in
percussion samples independently of that bank. The module caches the
converted timeline by source, PCM bank, revision and chip. Playlist
loading and cached seeking use the existing paths. The VGM renderer
applies a fade only to looped captures.

The native backend reports a capture error for scores with unverified
termination or loop conventions. Build and validate the native module
locally before replacing an installed plugin.
