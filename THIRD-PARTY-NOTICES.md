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
| **UniDic** — National Institute for Japanese Language and Linguistics (NINJAL) | GPL-2.0 / LGPL-2.1 / BSD-3 (triple) *(declared upstream)* | Used under the BSD-3-Clause arm; see the decision below. |
| **Tatoeba** sentence corpus | CC BY 2.0 FR *(declared upstream)* | Attribution required. |
| **KanjiVG** — Ulrich Apel | CC BY-SA 3.0 *(declared upstream)* | Attribution and share-alike. |
| **Japanese WordNet** | own licence, WordNet-derived *(declared upstream)* | Verify terms before redistribution. |
| **PP-OCRv5 models** — PaddlePaddle | Apache-2.0 *(declared upstream)* | Retain NOTICE. |
| **Noto Sans JP** (embedded font) | SIL Open Font License 1.1 *(declared upstream)* | Attribution; the font may not be sold on its own. |

### Decision — UniDic is used under its BSD-3-Clause arm

UniDic is offered under GPL-2.0 **or** LGPL-2.1 **or** BSD-3-Clause. KaiwaLens
relies on the **BSD-3-Clause** arm.

The choice is available because KaiwaLens does not link any UniDic code: it
reads the published dictionary *data* and imports it into a SQLite table. No
GPL or LGPL source is compiled, linked, or shipped, so neither copyleft arm is
triggered by our use. BSD-3-Clause is the least restrictive of the three and is
compatible with distributing KaiwaLens under MIT.

What BSD-3-Clause obliges us to do:

- retain the upstream copyright notice, the conditions, and the warranty
  disclaimer in this file (see the outstanding item below);
- **not** use NINJAL's name, or the names of its contributors, to endorse or
  promote KaiwaLens.

> **Outstanding:** the verbatim BSD notice from the UniDic distribution's
> `COPYING` file still has to be pasted in here. It is deliberately *not*
> paraphrased or reconstructed from memory — a licence notice reproduced
> approximately is not a licence notice. Copy it from the extracted
> `unidic-cwj-3.1.0` package the updater downloads.

### Decision — `corpus.db3` is not redistributed

Because JMdict, KANJIDIC2 and KanjiVG are share-alike (CC BY-SA), a built
`corpus.db3` containing them is a derivative of that data, and offering it for
download would require distributing it under BY-SA terms.

**KaiwaLens does not ship it.** The installer and the release ZIP contain no
corpus; the first-run screen downloads the data from its original sources and
builds the database on the user's own machine. This is a deliberate licensing
choice, not only a size one, and the packaging is what enforces it.

If a prebuilt corpus is ever offered, it must be published **separately** from
the application, under CC BY-SA 4.0, with attribution to EDRDG, Tatoeba and
Ulrich Apel — and that does not affect the MIT licence on KaiwaLens's own
source code, which is a separate work.

### Unresolved — JLPT vocabulary lists

`dicts/jlpt/n1.csv` … `n5.csv` are compiled into the binary (via `INCBIN`) and
copied by the installer, but their provenance is not recorded anywhere in this
repository and they are therefore **not covered by any entry above**.

JLPT level lists have not been published officially since the 2010 exam
revision; the lists in circulation are community reconstructions under varying
(often unstated) terms. Until the source of these files is established they are
an unattributed data dependency being shipped. Tracked in #292.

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
| Asio — Christopher Kohlhoff | Boost Software License 1.0 |
| readerwriterqueue — Cameron Desrochers | zlib |
| CLI11 — University of Cincinnati | BSD-3-Clause |
| picosha2 — okdshin | MIT |
| TinyLog — Lavrentii Ivanov | MIT |
| Lua | MIT *(declared upstream)* |
| LuaUnit — Philippe Fremy | BSD |
| GoogleTest — Google Inc. | BSD-3-Clause |
| ONNX Runtime — Microsoft | MIT *(declared upstream)* |
| OpenCV | Apache-2.0 *(declared upstream)* |
| Crow — ipkn, CrowCpp | BSD-3-Clause |

All of the above are compatible with distributing KaiwaLens under MIT.

Build- and test-only, not shipped in the installer or release ZIP, and listed
here for completeness rather than obligation: **GoogleTest** (BSD-3-Clause) and
**LuaUnit** (BSD).

### Present in the tree but not built

**`externals/llama.cpp/` — MIT.** A submodule, but nothing in the build
references it, so no llama.cpp code is compiled, linked, or distributed. It is
listed here so its presence is not mistaken for an undeclared dependency; if it
is ever wired into the build it belongs in the table above instead. Its future
is being decided in #293.

---

## 3. Reference material — not distributed

Two upstream checkouts may be present in a working tree. Both are excluded via
`.gitignore`, are not compiled, are not linked, and are not shipped.

**`externals/yomitan-master/` — GPL-3.0.** Reference material while studying
deinflection behaviour. No code has been copied from it. KaiwaLens's
deinflection engine and its Japanese rule table were written independently;
only the general algorithmic approach (rule chaining with grammatical condition
flags) is shared, and that approach predates Yomitan.

**`externals/mecab-master/` — tri-licensed GPL-2.0 / LGPL-2.1 / BSD-3-Clause.**
Reference material for the tokenizer evaluation in #317. Nothing is built from
it today. If MeCab is ever adopted, the BSD-3-Clause arm applies for the same
reason as UniDic above, and this section must be replaced by a real entry in
section 2 — a dependency that ships is not "reference material".

---

## 4. Acknowledgements

KaiwaLens would not exist without the volunteer work behind JMdict, KANJIDIC,
Tatoeba, KanjiVG and UniDic. Please consider supporting the
[EDRDG](https://www.edrdg.org/) and [Tatoeba](https://tatoeba.org/).
