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

## ONNX Runtime

| | |
|---|---|
| **Version** | 1.32.0 |
| **Licence** | MIT |
| **Website** | <https://onnxruntime.ai/> |
| **Source** | <https://github.com/microsoft/onnxruntime> (prebuilt packages from <https://github.com/microsoft/onnxruntime/releases/tag/v1.32.0>) |
| **macOS arm64** | `onnxruntime-osx-arm64-1.32.0.tgz`, SHA256 `8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043` |
| **Linux x64** | `onnxruntime-linux-x64-1.32.0.tgz`, SHA256 `bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503` |
| **Copyright** | Copyright (c) Microsoft Corporation |

**How it's used:** ONNX Runtime runs the neural-network models of the `ai` layer (stem separation and, later,
restoration), on the Apple Silicon GPU through its WebGPU or Core ML execution provider where an on-device check
passes, and on the CPU otherwise.
`cmake/OnnxRuntime.cmake` fetches Microsoft's official, unmodified prebuilt package above and copies its shared
library into the app bundle (`Contents/Frameworks/libonnxruntime.1.dylib`) and next to the test runner. The app
loads it at run time (`Source/AI/Runtime.cpp`); `Source/AI/InferenceSession.cpp` is the only other GEdit Studio code
that calls it.

**Licence compatibility:** the MIT licence is compatible with the GPL. Distributions must keep the copyright notice
and licence text below. The package also bundles third-party components under their own permissive licences,
listed in the `ThirdPartyNotices.txt` that ships with it.

```
MIT License

Copyright (c) Microsoft Corporation

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Rubber Band Library

| | |
|---|---|
| **Version** | 4.0.0 |
| **Licence** | GNU General Public License, version 2 or later (GPL-2.0-or-later) |
| **Website** | <https://breakfastquay.com/rubberband/> |
| **Source** | <https://breakfastquay.com/files/releases/rubberband-4.0.0.tar.bz2> |
| **SHA256** | `af050313ee63bc18b35b2e064e5dce05b276aaf6d1aa2b8a82ced1fe2f8028e9` |
| **Copyright** | Copyright 2007-2024 Particular Programs Ltd. (bundled components under `src/ext` keep their own notices) |

**How it's used:** Rubber Band time-stretches warped clips so they follow the project tempo, and shifts the pitch
of transposed clips, with optional formant preservation. `cmake/RubberBand.cmake` fetches the official release
tarball above and compiles its unmodified single-file build (`single/RubberBandSingle.cpp`, with its built-in
resampler and, on macOS, Apple's vDSP FFT) into a static library, `gedit_rubberband`, which is linked into the app.
`Source/DSP/Stretch/Stretcher.cpp` is the only GEdit Studio code that calls it.

**Licence compatibility:** Rubber Band is licensed under the GPL version 2 "or (at your option) any later
version", so it is used under GPL-3.0, which is how it's combined with GEdit Studio. The full GPL text is in the
`COPYING` file of the Rubber Band source.
