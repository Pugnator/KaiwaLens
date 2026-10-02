# Third-Party Notices

KaiwaLens is distributed under the MIT Licence (see `LICENSE`).

It bundles third-party **software** and third-party **dictionary data**. The
data carries obligations that the code licence does not — in particular
attribution and, for several sources, share-alike terms. Those are listed
first for that reason.

> Licences below were read from the vendored source trees where the project
> checks them out. Entries marked *(declared upstream)* were not verified from
> a local file — confirm them before a public release.

---

## 1. Dictionary and language data

This data is downloaded by `kaiwa_cli --update` and imported into
`corpus.db3`. It is **not** covered by KaiwaLens's MIT licence.

| Source | Licence | Notes |
|---|---|---|
| **JMdict / JMnedict** — Electronic Dictionary Research and Development Group (EDRDG) | CC BY-SA 4.0 *(declared upstream)* | Attribution required. EDRDG asks that applications using these files acknowledge them visibly. Share-alike applies to the data. |
| **KANJIDIC2** — EDRDG | CC BY-SA 4.0 *(declared upstream)* | As above. |
| **UniDic** — National Institute for Japanese Language and Linguistics (NINJAL) | GPL-2.0 / LGPL-2.1 / BSD-3 (triple) *(declared upstream)* | Used under the BSD-3-Clause arm; see the decision below. Its words, and since spec 033 its joining costs (the connection table in the archive's `matrix.bin`), reduced at build time to context groups and the exact costs among the most-used contexts, are in `corpus.db3`. |
| **Tatoeba** sentence corpus | CC BY 2.0 FR *(declared upstream)* | Attribution required. |
| **KanjiVG** — Ulrich Apel | CC BY-SA 3.0 *(declared upstream)* | Attribution and share-alike. |
| **Japanese WordNet** | own licence, WordNet-derived *(declared upstream)* | Verify terms before redistribution. |
| **PP-OCRv5 models** — PaddlePaddle | Apache-2.0 *(declared upstream)* | Retain NOTICE. |
| **Noto Sans JP** (embedded font) | SIL Open Font License 1.1 *(declared upstream)* | Attribution; the font may not be sold on its own. |
| **Kaiwa Fallback** (embedded font, `fonts/KaiwaFallback-Regular.ttf`) — Noto Sans whole, and parts of Noto Sans Math, Symbols, Symbols 2, Arabic, Hebrew, Ethiopic, Tifinagh, KR, SC and Noto Emoji, from google/fonts | SIL Open Font License 1.1 (`fonts/OFL.txt`, shipped beside the fonts) | A Modified Version under the OFL, renamed (the sources reserve no font names); its parts are listed in `fonts/KaiwaFallback-SOURCES.txt`, built by `tools/build_fallback_font.py`. May not be sold on its own. |

### Decision — UniDic is used under its BSD-3-Clause arm

UniDic is offered under GPL-2.0 **or** LGPL-2.1 **or** BSD-3-Clause. KaiwaLens
relies on the **BSD-3-Clause** arm.

The choice is available because KaiwaLens does not link any UniDic code: it
reads the published dictionary *data* and imports it into a SQLite table. The
joining costs (spec 033) are the same data: read from the archive's
`matrix.bin`, averaged over groups of contexts by a build step in this
repository (`src/kaiwa_core/cpp/corpus/unidic_joins.cc`), and written into
three tables beside the words. No
GPL or LGPL source is compiled, linked, or shipped, so neither copyleft arm is
triggered by our use. BSD-3-Clause is the least restrictive of the three and is
compatible with distributing KaiwaLens under MIT.

What BSD-3-Clause obliges us to do:

- retain the upstream copyright notice, the conditions, and the warranty
  disclaimer in this file (see the outstanding item below);
- **not** use NINJAL's name, or the names of its contributors, to endorse or
  promote KaiwaLens.

#### UniDic BSD notice, retained

```
Copyright (c) 2011-2013, The UniDic Consortium
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

 * Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

 * Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the
   distribution.

 * Neither the name of the UniDic Consortium nor the names of its
   contributors may be used to endorse or promote products derived
   from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

Its `COPYING` states the tri-licence directly: *"unidic-mecab is copyrighted
free software by the UniDic Consortium, and is released under any of the GPL
(see the file GPL), the LGPL (see the file LGPL), or the BSD License (see the
file BSD)."*

> **Provenance, stated rather than glossed over.** This text is transcribed
> from the `BSD` and `COPYING` files of the **unidic-mecab** distribution (as
> shipped in the `unidic-lite` package). KaiwaLens downloads
> **unidic-cwj-3.1.0**, a later distribution from the same consortium under
> the same tri-licence. The conditions above are the standard BSD-3-Clause
> terms and do not vary between versions, but **the copyright year range may**
> — 3.1.0 postdates 2013. Re-check the line against unidic-cwj-3.1.0's own
> `BSD` file when that package is next extracted, and correct the years here.
>
> The file could not be fetched directly to verify: `clrd.ninjal.ac.jp`
> refuses a TLS handshake from this toolchain (the application reaches it via
> vendored libcurl/OpenSSL, which negotiates successfully where the system
> stack does not).

### Decision — `corpus.db3` is published separately, under CC BY-SA 4.0

Because JMdict, KANJIDIC2 and KanjiVG are share-alike (CC BY-SA), a built
`corpus.db3` containing them is a derivative of that data, and offering it for
download requires distributing it under BY-SA terms.

**The installer still contains no corpus.** That has not changed and is not
only a size decision: an MIT-licensed installer carrying BY-SA data inside it
is the arrangement the licences do not permit, and keeping the corpus out of
the package is what enforces the separation.

**The corpus is offered as its own artifact**, on the terms the earlier
version of this section set out for exactly that case:

- published **separately** from the application, at
  `https://kaiwalens.org/corpus/`, never inside a release;
- under **CC BY-SA 4.0**, stated in each manifest and in `LICENSE.txt`
  beside the files, which is uploaded with them — a licence that stays in
  the source tree has not travelled with the work;
- with **attribution** to EDRDG, Tatoeba contributors, Ulrich Apel, NINJAL
  and NICT, in that same file (`installer/CORPUS-LICENSE.txt` in this
  repository);
- **after acceptance**: the first-run screen shows the licences and the
  download is disabled until the user accepts them, whichever road they
  then take.

One corpus is published: the complete one KaiwaLens reads. Until spec 029 a
trimmed copy for the word game and the phone was published too; it stays on
the server, frozen, and belongs to Kotoba Battle
(github.com/Pugnator/KotobaBattle). Both are derivatives of the same data and
carry the same terms.

None of this affects the MIT licence on KaiwaLens's own source code, which
is a separate work. Nor does it remove the other road: the application can
still compile a corpus from the original sources on the user's own machine
(`corpus.build_from_source`), and that path is unchanged.

### JLPT vocabulary lists — first-party

`dicts/jlpt/n1.csv` … `n5.csv` are **the author's own compilation**, not a
third party's work: they were assembled by hand for this project. They are
therefore covered by KaiwaLens's own MIT licence along with the rest of the
source, and need no entry in the tables below.

Worth stating explicitly because the files invite the opposite assumption:
JLPT level lists have not been published officially since the 2010 exam
revision, so most lists in circulation are community reconstructions under
varying and often unstated terms. These are not one of those. (Resolved
in #292.)

### Other projects' inflection tests — test data only

Not shipped: these are test cases, converted by `tools/fetch_grammar_cases.py`
and run by the suites `tests/lua/test_*_cases.lua` (2026-10-02).

- **kamiya-codec** (Ahmed Fasih, github.com/fasiha/kamiya-codec) — public
  domain (Unlicense). Its tests' word pairs are converted and committed in
  `tests/data/grammar/external/kamiya/cases.lua`, with the pages of Kamiya's
  *Handbook of Japanese Verbs* they cite.
- **jp-verb-deconjugator** (Copyright (c) 2017 mistval,
  github.com/mistval/jp-verb-deconjugator) — MIT. Its tests' phrase/word pairs
  are converted and committed in
  `tests/data/grammar/external/deconjugator/cases.lua`. The MIT notice:

  > Permission is hereby granted, free of charge, to any person obtaining a
  > copy of this software and associated documentation files (the
  > "Software"), to deal in the Software without restriction, including
  > without limitation the rights to use, copy, modify, merge, publish,
  > distribute, sublicense, and/or sell copies of the Software, and to permit
  > persons to whom the Software is furnished to do so, subject to the
  > following conditions: The above copyright notice and this permission
  > notice shall be included in all copies or substantial portions of the
  > Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
  > EXPRESS OR IMPLIED.

Fetched at test time into the ignored `tests/data/grammar/third_party/`, and
never committed, because their licences do not allow it here: Yomitan's
cases and 10ten Ja Reader's (GPL-3.0), JMdictDB's conjugation table, as
jconj copies it (GPL-2.0+), and UD Japanese GSDLUW (CC BY-SA 4.0).

### The tour's mock set — first-party

`src/kaiwa_app/tour/tour_mock.yml`, compiled into the application, holds the
words, meanings, example sentences, subtitles and stroke drawings the tour
shows on its pretend screen (spec 031). All of it was **written and drawn for
KaiwaLens** and is covered by its MIT licence: nothing in it is copied from
JMdict, KanjiVG or any other CC BY-SA source, so the installer still carries
no BY-SA data. The readings, accents, stroke counts and parts of speech in it
are facts, checked against the dictionaries by a test, not taken from them.

---

## 2. Bundled libraries

Verified from the licence files in each checkout unless marked otherwise.

| Component | Licence |
|---|---|
| Dear ImGui — Omar Cornut | MIT |
| GLFW — Marcus Geelnard, Camilla Löwy | zlib/libpng |
| glad (OpenGL loader) | MIT / public domain generator output *(declared upstream)* |
| SQLiteCpp — Sébastien Rombauts | MIT |
| SQLite | public domain *(declared upstream)* |
| libxml2 — Daniel Veillard | MIT (a few files carry equivalent notices with different copyright holders) |
| libcurl — Daniel Stenberg | curl licence (MIT/X derivative) |
| yaml-cpp — Jesse Beder | MIT |
| rapidcsv — Kristofer Berggren | BSD-3-Clause |
| readerwriterqueue — Cameron Desrochers | zlib |
| CLI11 — University of Cincinnati | BSD-3-Clause |
| picosha2 — okdshin | MIT |
| TinyLog — Lavrentii Ivanov | MIT |
| Lua | MIT *(declared upstream)* |
| LuaUnit — Philippe Fremy | BSD |
| GoogleTest — Google Inc. | BSD-3-Clause |
| ONNX Runtime — Microsoft | MIT *(declared upstream)* |
| OpenCV | Apache-2.0 *(declared upstream)* |
| nlohmann/json — Niels Lohmann | MIT |
| libarchive — Tim Kientzle and contributors | BSD-2-Clause *(declared upstream)* |
| MeCab — Taku Kudo, Nippon Telegraph and Telephone Corporation | GPL-2.0 / LGPL-2.1 / BSD-3 (triple) — used under the BSD-3-Clause arm; see below |
| FreeType 2.14.3 — The FreeType Project | FreeType License (FTL) / GPL-2.0 (dual) — used under the FTL; see below. Statically linked, built without zlib, bzip2, libpng, HarfBuzz or Brotli |

All of the above are compatible with distributing KaiwaLens under MIT.

Build- and test-only, not shipped in the installer or the package, and listed
here for completeness rather than obligation: **GoogleTest** (BSD-3-Clause),
**LuaUnit** (BSD), **imgui_test_engine** (the interface-test host; Omar Cornut,
the Dear ImGui Test Engine License) and, for converting the PP-OCR models once,
**Paddle2ONNX** (Apache-2.0) with **protobuf** (BSD-3-Clause).

Asio and Crow were listed here until 2026-09-30: they served the web server
deleted on 2026-09-18, and nothing in the tree uses them any more.

### The Windows installer's runtime libraries

The Windows build is made with MSYS2's UCRT64 toolchain, and the installer
carries the libraries from it that the program loads, each as the unmodified
DLL MSYS2 builds (`CMakeLists.txt`, "Copy UCRT64 / MinGW runtime DLLs";
`tools/check_shipped_dlls.py` checks that the set is complete). Their sources
are MSYS2's packages of the same names. The licences below are as each project
declares them; check them against the MSYS2 packages at a release that changes
the set.

| Library (DLL) | Licence |
|---|---|
| GCC runtime (`libgcc_s_seh-1`, `libstdc++-6`) | GPL-3.0-or-later with the GCC Runtime Library Exception 3.1, which allows it here |
| mingw-w64 winpthreads (`libwinpthread-1`) | MIT and BSD-3-Clause *(declared upstream)* |
| OpenSSL 3 (`libssl-3-x64`, `libcrypto-3-x64`), libcurl's TLS since #383 | Apache-2.0 |
| libarchive (`libarchive-13`) | BSD-2-Clause |
| bzip2 (`libbz2-1`) | bzip2-1.0.6 (BSD-style) |
| xz / liblzma (`liblzma-5`) | 0BSD |
| Zstandard (`libzstd`) | BSD-3-Clause (dual with GPL-2.0; used under BSD-3-Clause) |
| LZ4 (`liblz4`) | BSD-2-Clause |
| libb2, BLAKE2 (`libb2-1`) | CC0-1.0 |
| zlib (`zlib1`) | Zlib |
| Expat (`libexpat-1`) | MIT |
| Brotli (`libbrotlidec`, `libbrotlicommon`) | MIT |
| nghttp2 (`libnghttp2-14`) | MIT |
| libssh2 (`libssh2-1`) | BSD-3-Clause |
| GNU libiconv (`libiconv-2`) | LGPL-2.1-or-later |
| GNU gettext runtime (`libintl-8`) | LGPL-2.1-or-later |
| GNU libidn2 (`libidn2-0`) | LGPL-3.0-or-later or GPL-2.0-or-later; used under the LGPL |
| GNU libunistring (`libunistring-5`) | LGPL-3.0-or-later or GPL-2.0-or-later; used under the LGPL |
| Microsoft Visual C++ runtime (`msvcp140`, `vcruntime140`, `vcruntime140_1`), which ONNX Runtime needs | Microsoft's redistributable terms for the Visual C++ runtime |

The four LGPL libraries are separate DLLs beside the program, loaded
dynamically and unmodified: anyone may replace them with their own build of
the same interface, which is what the LGPL asks. The Linux `.deb` carries none
of these: it depends on the distribution's own packages, which `dpkg-shlibdeps`
names in its `Depends`.

### Decision — FreeType is used under the FreeType License

FreeType is offered under the FreeType License (`externals/freetype/docs/FTL.TXT`)
**or** GPL-2.0, one or the other (`externals/freetype/LICENSE.TXT`). KaiwaLens
uses the **FTL**: it is BSD-like and compatible with distributing KaiwaLens
under MIT. Its one further obligation is to credit the project in the
product's documentation, which this line does:

> Portions of this software are copyright © 2026 The FreeType Project
> (www.freetype.org). All rights reserved.

### Decision — MeCab is used under its BSD-3-Clause arm

MeCab is offered under GPL-2.0 **or** LGPL-2.1 **or** BSD-3-Clause, at the
recipient's choice. Its `COPYING` states this directly: *"MeCab is copyrighted
free software by Taku Kudo and Nippon Telegraph and Telephone Corporation, and
is released under any of the GPL (see the file GPL), the LGPL (see the file
LGPL), or the BSD License (see the file BSD)."* KaiwaLens elects the
BSD-3-Clause arm, which imposes only attribution and is compatible with
distributing KaiwaLens under MIT. The GPL arm is not selected and its terms do
not apply.

Unlike UniDic — which is data KaiwaLens reads — MeCab is **code that is
compiled and linked into `kaiwa_core`** (`cmake/mecab.cmake`, built when
`KAIWA_WITH_MECAB=ON`, the default since #317). The BSD arm's binary-form
condition therefore applies to our releases, and is satisfied by reproducing
the notice below in this file, which ships with the installer and release ZIP.

Two source files carry KaiwaLens patches, both guarded by `MECAB_STATIC` and
documented in `externals/mecab/README.md`: `src/mecab.h` gains a plain-linkage
branch (upstream offers only dllexport/dllimport), and `src/libmecab.cpp`
routes the error channel through a `__thread` buffer instead of `DllMain`,
which a static library has no way to run. Neither changes the analysis, and
the BSD arm permits modification provided the notice is retained.

The dictionary MeCab runs on is UniDic, covered separately in section 1. It is
downloaded by the user's own install, not redistributed by us.

#### MeCab BSD notice, retained

Reproduced verbatim from `externals/mecab/BSD`:

```
Copyright (c) 2001-2008, Taku Kudo
Copyright (c) 2004-2008, Nippon Telegraph and Telephone Corporation
All rights reserved.

Redistribution and use in source and binary forms, with or without modification, are
permitted provided that the following conditions are met:

 * Redistributions of source code must retain the above
   copyright notice, this list of conditions and the
   following disclaimer.

 * Redistributions in binary form must reproduce the above
   copyright notice, this list of conditions and the
   following disclaimer in the documentation and/or other
   materials provided with the distribution.

 * Neither the name of the Nippon Telegraph and Telegraph Corporation
   nor the names of its contributors may be used to endorse or
   promote products derived from this software without specific
   prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

The `AUTHORS`, `COPYING`, `GPL`, `LGPL` and `BSD` files are kept alongside the
vendored sources in `externals/mecab/` so the full grant travels with the code.

---

## 3. Reference material — not distributed

Two upstream checkouts may be present in a working tree. Both are excluded via
`.gitignore`, are not compiled, are not linked, and are not shipped.

**`externals/yomitan-master/` — GPL-3.0.** Reference material while studying
deinflection behaviour. No code has been copied from it. KaiwaLens's
deinflection engine and its Japanese rule table were written independently;
only the general algorithmic approach (rule chaining with grammatical condition
flags) is shared, and that approach predates Yomitan.

MeCab used to be listed here as reference material. It is now vendored at
`externals/mecab/`, compiled into `kaiwa_core`, and shipped — so it has moved
to the bundled table in section 2, with its notice below.

---

## 4. Acknowledgements

KaiwaLens would not exist without the volunteer work behind JMdict, KANJIDIC,
Tatoeba, KanjiVG and UniDic. Please consider supporting the
[EDRDG](https://www.edrdg.org/) and [Tatoeba](https://tatoeba.org/).
