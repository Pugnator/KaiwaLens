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
| **UniDic** — National Institute for Japanese Language and Linguistics (NINJAL) | GPL-2.0 / LGPL-2.1 / BSD-3 (triple) *(declared upstream)* | One arm must be chosen and honoured; see the open question below. |
| **Tatoeba** sentence corpus | CC BY 2.0 FR *(declared upstream)* | Attribution required. |
| **KanjiVG** — Ulrich Apel | CC BY-SA 3.0 *(declared upstream)* | Attribution and share-alike. |
| **Japanese WordNet** | own licence, WordNet-derived *(declared upstream)* | Verify terms before redistribution. |
| **PP-OCRv5 models** — PaddlePaddle | Apache-2.0 *(declared upstream)* | Retain NOTICE. |
| **Noto Sans JP** (embedded font) | SIL Open Font License 1.1 *(declared upstream)* | Attribution; the font may not be sold on its own. |

### Open question — redistribution of `corpus.db3`

Because JMdict, KANJIDIC2 and KanjiVG are share-alike (CC BY-SA), a **built
`corpus.db3` that contains them is a derivative of that data**, and offering it
for download likely requires distributing it under BY-SA terms — separately
from, and without affecting, the MIT licence covering KaiwaLens's own source
code. This must be settled before shipping a prebuilt corpus. Building the
corpus on the user's machine (the current default) avoids the question.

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
| tgbot-cpp — Oleg Morozenkov | MIT |
| llama.cpp — Georgi Gerganov | MIT |

All of the above are compatible with distributing KaiwaLens under MIT.

---

## 3. Reference material — not distributed

`externals/yomitan-master/` may be present in a working tree as reference
material while studying deinflection behaviour. **Yomitan is GPL-3.0.** It is
excluded via `.gitignore`, is not compiled, is not linked, and no code has been
copied from it. KaiwaLens's deinflection engine and its Japanese rule table
were written independently; only the general algorithmic approach (rule
chaining with grammatical condition flags) is shared, and that approach
predates Yomitan.

---

## 4. Acknowledgements

KaiwaLens would not exist without the volunteer work behind JMdict, KANJIDIC,
Tatoeba, KanjiVG and UniDic. Please consider supporting the
[EDRDG](https://www.edrdg.org/) and [Tatoeba](https://tatoeba.org/).
