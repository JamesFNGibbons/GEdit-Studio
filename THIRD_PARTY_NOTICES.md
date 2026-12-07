# Third-party notices

GEdit Studio is licensed under GPL-3.0-or-later (see [LICENSE](LICENSE)). It includes or links the third-party
components below. None of them are copied into this repository: CMake downloads each one, pinned to a version and
checksum, into `build/_deps` when you configure the build.

## LAME (libmp3lame)

| | |
|---|---|
| **Version** | 3.100 |
| **Licence** | GNU Library General Public License, version 2 or later (LGPL-2.0-or-later) |
| **Website** | <https://lame.sourceforge.io/> |
| **Source** | <https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz> |
| **SHA256** | `ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e` |
| **Copyright** | Copyright (c) 1999-2017 Mike Cheng, Mark Taylor, Takehiro Tominaga, Robert Hegemann, Gabriel Bouvigne, Alexander Leidinger and the LAME Project (see the headers of each source file) |

**How it's used:** LAME is the MP3 encoder behind *Export Audio → MP3* (CBR or VBR, 128–320 kbps, ID3v2 title and
artist tags). `cmake/Lame.cmake` fetches the official release tarball above and compiles the unmodified C sources
of `libmp3lame` into a static library, `gedit_lame`, which is linked into the app. Only the encoder is built: the
mpglib decoder, the frontend and the assembly/SIMD code are left out. `Source/IO/Detail/Mp3Encoder.cpp` is the
only GEdit Studio code that calls it.

**Licence compatibility:** Section 3 of the LGPL-2.0 allows the library to be used under the GNU GPL version 2 or
any later version instead, and so under GPL-3.0, which is how it's combined with GEdit Studio. GEdit Studio's
complete source, including the build scripts, is available under the GPL, so users can also rebuild the app
against a modified LAME, as the LGPL requires. The MP3 patents have expired.

The full LGPL text is in the `COPYING` file of the LAME source and at <https://www.gnu.org/licenses/old-licenses/lgpl-2.0.html>.
