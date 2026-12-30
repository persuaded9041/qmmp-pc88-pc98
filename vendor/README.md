# Third-party sources

- [PMDWin / pmdmini](https://github.com/gzaffin/pmdmini/tree/230ad9f8a8af5cdb8c8812c2c0b1551956817bf2), revision `230ad9f8a8af5cdb8c8812c2c0b1551956817bf2`: GPL-2.0; see `pmdmini/LICENSE.md` and individual notices. The timing extension reports PCM loop boundaries and skipped samples.
- [ymfm](https://github.com/aaronsgiles/ymfm), Aaron Giles, BSD-3-Clause: the identical OPN source included in that pmdmini revision is shared by PMD and VGM. See `pmdmini/src/ymfm/LICENSE`.
- [98fmplayer](https://github.com/myon98/98fmplayer), Takamichi Horikawa, BSD-2-Clause: FMP sequencing, PPZ8 and libopna, revision `4fa914e4b2b994cb3ccf92d571a20a7cdf1fe36a`. The identical libopna sources are shared by FMP and VGM. See `98fmplayer/LICENSE`.
- [Qmmp 2.3.3](https://qmmp.ylsoftware.com/): GPL-2.0-or-later API headers from the upstream source archive; see `qmmp-2.3.3/COPYING` and `qmmp-2.3.3/AUTHORS`. The suite links to the installed Qmmp library.

- [Unicorn](https://github.com/unicorn-engine/unicorn), GPL-2.0: native x86 emulation for MSB, pinned to version 2.1.4 and linked statically into the capture helper. Binary packages include the upstream source and license notices.
- MBMUSic 1.02a: the decoder runs the user's own compatible driver; no driver binary is distributed.

Original notices are retained. The suite's adapter code is GPL-2.0-only.
No music, ROM or sample bank is included.
