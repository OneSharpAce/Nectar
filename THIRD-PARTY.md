# Third-party code and art

Nectar's own code is under the MIT License ([LICENSE](LICENSE)). These parts
come from others and keep their own licences. HuniePop itself, and the
screenshots of it in `docs/media`, are HuniePot's: see the README's
[Legal](README.md#legal) section.

| What | Where | Author | Licence |
|---|---|---|---|
| stb_image (JPEG and PNG reading; the converter) | `third_party/stb` | Sean Barrett, [nothings/stb](https://github.com/nothings/stb) | Public domain or MIT (at the end of `stb_image.h`) |
| stb_vorbis (Ogg Vorbis decoding; the converter) | `third_party/stb` | Sean Barrett, [nothings/stb](https://github.com/nothings/stb) | Public domain or MIT (at the end of `stb_vorbis.c`) |
| rg_etc1 (ETC1 encoding and decoding; the converter and the preview tool) | `third_party/rg_etc1` | Rich Geldreich, [richgel999/rg-etc1](https://github.com/richgel999/rg-etc1) | zlib (at the end of `rg_etc1.h`) |
| The DSP firmware dump (makes `sd:/3ds/dspfirm.cdc`) | `platform/backends/3ds/dsp_dump.cpp` | follows [DSP1](https://github.com/zoogie/DSP1) by zoogie, with its LZSS decompressor from ctrtool (by neimod; now in [Project_CTR](https://github.com/3DSGuy/Project_CTR), which has no licence file for it) | MIT (notice below) |
| Easing curves | `core/src/ease.cpp` | Robert Penner's easing equations, re-implemented | BSD (notice below) |
| The stylus in the tap hint | `art/stylus*.png` | "Normal.cur" by globalreject, [rw-designer.com](https://www.rw-designer.com/cursor-detail/7091) (cropped, scaled, smoothed and given a shadow for Nectar; [art/CREDITS.md](art/CREDITS.md)) | "Attribution Required (CC by)", [rw-designer.com/licenses](https://www.rw-designer.com/licenses) |

stb and rg_etc1 are only in the converter (and rg_etc1 in the preview
tool), not in the 3DS app. The 3DS app links devkitPro's libctru, citro3d
and citro2d (zlib licence), with devkitARM's newlib and GCC runtime.

The release downloads also carry programs built from others' code: .NET and
Windows Forms in Nectar Setup.exe, MinGW-w64's GCC runtime DLLs beside the
Windows converter, and on Linux and Mac innoextract (with Boost, liblzma,
and on Linux zlib and bzip2 built in), .NET, Avalonia, SkiaSharp,
HarfBuzzSharp, SharpCompress and the Inter typeface.
[tools/release/THIRD-PARTY.txt](tools/release/THIRD-PARTY.txt), which ships
in each download, has their notices.

## DSP1

```
Copyright (C) 2017 zoogie

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Robert Penner's easing equations

```
TERMS OF USE - EASING EQUATIONS

Open source under the BSD License.

Copyright (c) 2001 Robert Penner
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

  * Redistributions of source code must retain the above copyright notice,
    this list of conditions and the following disclaimer.
  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.
  * Neither the name of the author nor the names of contributors may be used
    to endorse or promote products derived from this software without
    specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```
