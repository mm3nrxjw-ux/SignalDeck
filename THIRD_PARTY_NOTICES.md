# Third-Party Notices

SignalDeck v1.3.0b (Demo Beta) is distributed under the GNU General Public License v3.0 (see `LICENSE`). It incorporates or links the following third-party components. Full licence texts are provided in the `licenses/` folder.

| Component | Version / source | Licence | Used for |
| --- | --- | --- | --- |
| **ft8_lib** | https://github.com/kgoba/ft8_lib (snapshot in build tree) | MIT | FT8/FT4 encoding, LDPC, message packing, FFT and monitor |
| **cJSON** | v1.7.18 — https://github.com/DaveGamble/cJSON | MIT | JSON state, command, log and SSE serialisation |
| **Codec2** | 1.2.0 — https://github.com/drowe67/codec2 | LGPL-2.1 | FreeDV 1600 / 700D / 700C / 800XA speech codec and FreeDV API |
| **wspr-decoder** | WSPR decoder components: `fano.c`, `fano.h`, `tab.c`, `mettab.c`, `wsprd_utils.c`, `wsprd_utils.h` (based on Joe Taylor K1JT's wsprd and Phil Karn KA9Q's Fano decoder) | GPL-3.0 | WSPR convolutional/Fano decoding and callsign/locator unpacking |

## Included source

- SignalDeck application source: `source/` (C backend, embedded web UI, build files, tests).
- wspr-decoder corresponding source for the GPLv3 components linked into the binary: `source/third_party/wspr-decoder/` together with its `COPYING` (GPL-3.0).
- Upstream projects for ft8_lib, cJSON and Codec2 are available at the URLs above. Codec2 is statically linked in this build; its source and build instructions are available from the upstream project and from the SignalDeck build tree used to produce this package. SignalDeck's own source is included, allowing relinking with a modified Codec2 library.

## Licence texts

- `LICENSE` — GNU General Public License v3.0 (also `licenses/GPL-3.0.txt`).
- `licenses/LGPL-2.1.txt` — GNU Lesser General Public License v2.1 (Codec2).
- `licenses/MIT-ft8_lib.txt` — ft8_lib MIT licence.
- `licenses/MIT-cJSON.txt` — cJSON MIT licence.

## Notes

- Codec2 is licensed under LGPL-2.1; this package statically links Codec2. You may relink SignalDeck against a modified Codec2 library using the included source and build files.
- wspr-decoder is licensed under GPL-3.0; accordingly the combined SignalDeck binary is conveyed under GPL-3.0.
- No warranty is provided. Amateur radio transmission is subject to your national licence conditions and band plan; you are responsible for ensuring legal and safe operation.
