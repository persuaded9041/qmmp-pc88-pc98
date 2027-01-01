# Third-party sources

- [PMDWin / pmdmini](https://github.com/gzaffin/pmdmini/tree/230ad9f8a8af5cdb8c8812c2c0b1551956817bf2), revision `230ad9f8a8af5cdb8c8812c2c0b1551956817bf2`: GPL-2.0; see `pmdmini/LICENSE.md` and individual notices. The timing extension reports PCM loop boundaries and skipped samples.
- [ymfm](https://github.com/aaronsgiles/ymfm), Aaron Giles, BSD-3-Clause: the identical OPN source included in that pmdmini revision is shared by PMD and VGM. See `pmdmini/src/ymfm/LICENSE`.
- [98fmplayer](https://github.com/myon98/98fmplayer), Takamichi Horikawa, BSD-2-Clause: FMP sequencing, PPZ8 and libopna, revision `4fa914e4b2b994cb3ccf92d571a20a7cdf1fe36a`. The identical libopna sources are shared by FMP and VGM. See `98fmplayer/LICENSE`.
- [Qmmp 2.3.3](https://qmmp.ylsoftware.com/): GPL-2.0-or-later API headers from the upstream source archive; see `qmmp-2.3.3/COPYING` and `qmmp-2.3.3/AUTHORS`. The suite links to the installed Qmmp library.

- [libmbmus](https://github.com/persuaded9041/libmbmus), GPL-2.0-only: native MSB sequencing and VGM conversion. The Git submodule pins the source at v0.1.0; see `libmbmus/LICENSE`. The plugin links it statically.

Original notices are retained. The suite's adapter code is GPL-2.0-only.
No music, ROM or sample bank is included.
