# Third-party software

TP4Droid is free software under the GNU General Public License, version 3 only (see
[LICENSE](LICENSE)).

Copyright (C) 2026 cricastrocoli
Copyright (C) 2026 Chris Bradshaw (thebradshaw), for Top Gear PC, the port it is based on

It is built from, and its APK contains, the following:

| Component | Authors | License | Source |
|---|---|---|---|
| Top Gear PC | Chris Bradshaw (thebradshaw) | GPL-3.0-only | https://github.com/thebradshaw/topgear-pc |
| LakeSnes (`third_party/lakesnes`, with changes listed in its SOURCE.txt) | angelo_wf and contributors | MIT | https://github.com/angelo-wf/LakeSnes |
| SDL 3.2.24 (native library and Android Java classes) | Sam Lantinga and contributors | zlib | https://github.com/libsdl-org/SDL |
| rcheevos 12.5.0 (`third_party/rcheevos`) | RetroAchievements.org | MIT | https://github.com/RetroAchievements/rcheevos |
| zlib (Android's own, linked) | Jean-loup Gailly, Mark Adler | zlib | https://zlib.net |

The repository also holds these, which the Android app does not use:

| Component | Authors | License | Where |
|---|---|---|---|
| stb_image, stb_truetype | Sean Barrett and contributors | MIT or public domain | `third_party/stb` |
| Noto Sans (subsets) | The Noto Project Authors | SIL OFL 1.1 | `third_party/fonts`, OFL.txt |
| DejaVu Sans (one arrow) | DejaVu authors, Bitstream | Bitstream Vera / DejaVu | `third_party/fonts`, DejaVu-LICENSE.txt |

## Not covered by the GPL

The games themselves. Top Gear, Top Gear 2 and Top Gear 3000, their ROMs, graphics, music,
sound, text and names, and the DSP-4 chip's firmware belong to their owners. None of them are
in this repository or in the APK, and nothing here grants any rights to them: you need your own
copies. The screenshots in `docs/screenshots/` show the games running, only to illustrate this
app, and what they show stays the property of its owners.

Top Gear is a trademark of its owners; Super NES and Mega Drive are trademarks of Nintendo and
Sega. This is a fan project, not affiliated with or endorsed by Kemco, Gremlin Graphics,
Vic Tokai, Nintendo or Sega.

## LakeSnes (MIT)

```
MIT License

Copyright (c) 2021-2023 angelo_wf and contributors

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

## rcheevos (MIT)

```
MIT License

Copyright (c) 2018 RetroAchievements.org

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

## SDL (zlib)

```
Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>
  
This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:
  
1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required. 
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```
