[![Linux CI](https://github.com/Pugnator/KaiwaLens/actions/workflows/linux_build.yml/badge.svg)](https://github.com/Pugnator/KaiwaLens/actions/workflows/linux_build.yml)
[![Windows CI](https://github.com/Pugnator/KaiwaLens/actions/workflows/windows_build.yml/badge.svg)](https://github.com/Pugnator/KaiwaLens/actions/workflows/windows_build.yml)

# KaiwaLens

**Read Japanese from anywhere on your screen — and actually understand it.**

KaiwaLens is an offline Japanese reading companion. Point it at any region of
your screen — a game, a manga page, a PDF, a video subtitle, a website that
blocks text selection — and it OCRs the Japanese, splits it into real words,
and shows readings, meanings, and example sentences on the spot. Under the hood
sits a C++20 engine with a multi-dictionary corpus, a UniDic-powered
morphological analyzer, Lua automation, and Anki integration.

How the pieces fit together — the layering, the game architecture, the
grammar stack, and the rules that keep the core UI-free — is documented in
[ARCHITECTURE.md](./ARCHITECTURE.md).

## Why KaiwaLens?

- **Reads pixels, not just text.** Screen-capture OCR (PaddleOCR) means you can
  look up words in anything on screen, including apps that don't expose
  selectable text.
- **Grammar-aware, not just dictionary matching.** A UniDic morphological
  analyzer segments inflected verb chains correctly — `勉強しています` →
  `勉強 / し / て / い / ます` — and recovers dictionary forms
  (`食べました` → `食べる`) with part-of-speech and conjugation type. Naive
  longest-match dictionary lookups can't do this.
- **Hover to learn.** Recognised text is tokenized and color-coded; hold **Alt**
  and hover any word to pop its dictionary card automatically.
- **Fully offline after setup.** Local dictionaries, local OCR, and an optional
  local LLM. No accounts, no telemetry.
- **Open source, MIT-licensed.**

## Applications

KaiwaLens ships as several front-ends over one shared engine:

| Front-end | Platform | What it does |
| --------- | -------- | ------------ |
| **Desktop overlay** (`kaiwa_app`) | Windows | Translucent always-on overlay: screen-capture OCR, hover-to-lookup, dictionary search, grammar analysis, Anki deck browser, and settings. |
| **Word games** (`kotoba_app`) | Windows | *Kotoba Battle* as a standalone app with its own installer: fifteen learning-game modes — kana Wordle, kanji lookalike duels, assemble-the-kanji, sentence rebuilding, grammar-pattern cloze, loanword→native, compound-chain card games, same-sound and opposite-word duels — with XP, streaks, daily challenges, and JLPT/textbook-curriculum scoping. |
| **Command-line tool** (`kaiwa_cli`) | Windows · Linux | Scriptable access to the whole engine: tokenize/lemmatize, kana↔romaji conversion, dictionary updates, Lua automation, and Anki push. |

## Feature highlights

- **Screen OCR → instant lookup** (Windows) via PaddleOCR native inference (ONNX Runtime).
- **Grammar-aware tokenization** — maximum-matching segmentation refined by a
  UniDic minimum-cost lattice, so conjugated forms and verb chains split the way
  a reader expects.
- **Dictionary-form recovery (lemmatization)** — surface → citation form with POS
  and conjugation type, straight from UniDic.
- **Multi-corpus dictionaries** — JMdict, KANJIDIC, JLPT frequency lists,
  UniDic (600k+ morphemes), Tatoeba example sentences, and WordNet synonyms,
  all in a single SQLite corpus.
- **Kana tools** — hiragana ↔ katakana ↔ romaji ↔ Cyrillic (kiriji) conversion.
- **Anki integration** — add and sync cards through [AnkiConnect](https://foosoft.net/projects/anki-connect/).
- **Lua scripting** — automate the engine and drive regression tests.
- **Learning games** — *Kotoba Battle*: fifteen modes built on the corpus and
  the grammar engine, from kanji-lookalike duels (distractors chosen by a
  component-similarity model) to rebuilding tokenized Tatoeba sentences.
  Every mode enforces one design rule: a wrong answer is never defensibly
  correct.

## Desktop hotkeys

| Shortcut | Action |
| -------- | ------ |
| `Ctrl+Alt+X` | Screen-capture OCR |
| `Ctrl+Alt+S` | Dictionary search |
| `Ctrl+Alt+G` | Grammar analysis |

## CLI quick tour

```shell
# Segment a sentence into words (grammar-aware)
kaiwa_cli --tokenize="日本語を勉強しています"

# Morphological analysis: surface → dictionary form + POS + conjugation
kaiwa_cli --morph="食べました"
kaiwa_cli --lemma="行った"

# Kana / romaji conversion
kaiwa_cli --string="こんにちは" --romaji

# Build or refresh a dictionary
kaiwa_cli --update --dict=JMDICT --force

# Push a card to Anki (AnkiConnect must be running)
kaiwa_cli anki add 勉強 --reading べんきょう --meaning "study"
```

> Morphological features (`--morph`, `--lemma`, and the tokenizer's grammar
> refinement) require the UniDic dictionary:
> `kaiwa_cli --update --dict=UNIDIC --force`.

## Platform support

| Capability | Windows | Linux |
| ---------- | :-----: | :---: |
| Core engine + dictionary corpus | ✅ | ✅ |
| `kaiwa_cli` command-line tool | ✅ | ✅ |
| Desktop overlay app (Dear ImGui) | ✅ | — |
| Screen-capture OCR (PaddleOCR) | ✅ | — |
| Installer + background auto-update | ✅ | — |
| Web mini-app server (Crow) | — | ✅ |

Windows is the primary desktop target (built with MSYS2 UCRT64 / GCC). Linux is
the target for the CLI and server. macOS is not currently targeted.

## Repository layout

- `src/kaiwa_core/` – core engine (dictionaries, morphology, Unicode helpers, Lua bindings).
- `src/kaiwa_app/` – Windows GUI overlay, PaddleOCR integration, and auxiliary tools.
- `src/kotoba_app/` – the standalone word-game app (shares the battle window sources with `kaiwa_app`; no OCR dependencies).
- `src/kaiwa_cli/` – command line client built on [CLI11](https://github.com/CLIUtils/CLI11).
- `src/llm/` – llama.cpp wrapper, parked and not built; see `src/llm/README.md`.
- `src/kaiwa_ocr/` – OCR abstraction layer.
- `src/kaiwa_updater/` – retired ZIP self-update helper; built by nothing, superseded by the in-app installer hand-off.
- `dicts/` – build recipes and documentation for dictionary sources.
- `fonts/` – bundled UI fonts (Noto Sans JP).
- `tests/` – GoogleTest C++ suites plus Lua regression harnesses.

## Building KaiwaLens

### Prerequisites

- CMake **3.21** or newer.
- A current C++ toolchain. MSYS2 `ucrt64` GCC is the shipping toolchain and
  builds everything. MSVC 2022 builds the engine, the CLI and the test suite;
  the ImGui shells, OCR and the installers have not been attempted there —
  see [docs/MSVC-BUILD.md](docs/MSVC-BUILD.md).
- Ninja or another generator supported by CMake.
- Git, Python 3.8+ (for scripts), and curl/wget if building behind a proxy.

On Windows the repository expects MSYS2 runtime DLLs on `PATH`. Linux builds
require development packages for OpenSSL, zlib, and OpenGL/GLX.

### Configure and build

```shell
cmake -B build -G Ninja
cmake --build build --config Debug
```

Useful CMake options (all cache variables):

| Option | Default | Description |
| ------ | ------- | ----------- |
| `KAIWA_LENS_WITH_APP` | `ON` (Windows) | Build the ImGui desktop app. |
| `KAIWA_LENS_WITH_CMDTOOL` | `ON` | Build the CLI front-end. |
| `KAIWA_LENS_WITH_TESTS` | `ON` | Enable GoogleTest targets. |
| `KAIWA_LENS_WITH_SERVER` | `ON` (Linux) | Build the Crow-based mini-app web server. |
| `KAIWA_WITH_PADDLEOCR` | `ON` (Windows) | Build with PaddleOCR native inference via ONNX Runtime. |

When `KAIWA_WITH_PADDLEOCR=ON`, the build downloads ONNX Runtime, Paddle2ONNX (+ protobuf), and PP-OCRv3 model checkpoints. Downloads occur once per build directory. Disable the flag for offline environments and stage the assets manually instead.

### Running tests

The convenience script orchestrates both Lua and C++ suites:

```shell
python scripts/run_integration_tests.py
```

Handy arguments:

- `--skip-lua` / `--skip-cpp` – restrict the run to one side of the house.
- `--lua-test <pattern>` – execute a subset of Lua specs.
- `--build-dir <dir>` / `--config <cfg>` – reuse an existing build tree.
- `--fresh-dict` (or `KAIWA_FORCE_DICT_RESET=1`) – rebuild JMdict before testing.

The first Lua run downloads JMdict and rebuilds the corpus, so budget a few extra minutes for the initial pass.

## Third-party libraries & assets

KaiwaLens would not exist without the open-source ecosystem. The project bundles or links against the following notable components:

### Core & Networking

- [Lua 5.4.8](https://www.lua.org/) – MIT License (downloaded at build time).
- [Asio (standalone)](https://think-async.com/Asio) – Boost Software License 1.0.
- [libcurl](https://curl.se/libcurl/) – curl License (MIT-like).
- [OpenSSL](https://www.openssl.org/) – Apache License 2.0 / OpenSSL License (system dependency).
- [libxml2](http://xmlsoft.org/) – MIT License.
- [SQLite3](https://www.sqlite.org/) (Public Domain) via [SQLiteCpp](https://github.com/SRombauts/SQLiteCpp) – MIT License.
- [yaml-cpp](https://github.com/jbeder/yaml-cpp) – MIT License.
- [rapidcsv](https://github.com/d99kris/rapidcsv) – BSD 3-Clause License.
- [libarchive](https://www.libarchive.org/) – BSD 2-Clause License (system dependency).
- [picosha2](https://github.com/okdshin/PicoSHA2) – MIT License (single-header SHA-256, used by updater).
- [TinyLog](https://github.com/Pugnator/TinyLog) – MIT License (logging, same author).

### GUI & Desktop

- [Dear ImGui](https://github.com/ocornut/imgui) – MIT License.
- [GLFW](https://www.glfw.org/) – zlib/libpng License.
- [glad](https://github.com/Dav1dde/glad) – Public Domain / MIT (generated loader).
- [readerwriterqueue](https://github.com/cameron314/readerwriterqueue) – Simplified BSD License.

### OCR pipeline (optional, Windows)

- [PaddleOCR](https://github.com/PaddlePaddle/PaddleOCR) – Apache License 2.0 (model weights).
- [ONNX Runtime](https://github.com/microsoft/onnxruntime) – MIT License (downloaded at build time).
- [Paddle2ONNX](https://github.com/PaddlePaddle/Paddle2ONNX) – Apache License 2.0 (downloaded at build time).
- [protobuf](https://github.com/protocolbuffers/protobuf) – BSD 3-Clause License (downloaded at build time, required by Paddle2ONNX).
- [OpenCV](https://opencv.org/) – Apache License 2.0 (system dependency, image processing).

### Web server (Linux)

- [Crow / CrowCpp](https://github.com/CrowCpp/Crow) – BSD 3-Clause License (mini-app web server).
- [llama.cpp](https://github.com/ggerganov/llama.cpp) – MIT License (submodule; the local-LLM experiment in `src/llm` is not built by any target).

### CLI & Testing

- [CLI11](https://github.com/CLIUtils/CLI11) – BSD 3-Clause License (CLI client).
- [GoogleTest](https://github.com/google/googletest) – BSD 3-Clause License (test harnesses).
- [LuaUnit](https://github.com/bluebird75/luaunit) – BSD 2-Clause License (Lua test framework).

### Fonts

- [Noto Sans JP](https://fonts.google.com/noto/specimen/Noto+Sans+JP) – SIL Open Font License 1.1.

Each library retains its own license; consult the `externals/` subdirectories and submodule roots for full texts. Build-time downloads (Lua, ONNX Runtime, Paddle2ONNX, protobuf) carry their own license terms—see the respective upstream repositories. PaddleOCR model downloads are redistributed directly from the official CDN and remain under PaddlePaddle's licensing terms.

## Data sources

The dictionary pipeline relies on publicly available datasets, including JMdict, KANJIDIC, and JLPT frequency lists. Those corpora are copyright the Electronic Dictionary Research and Development Group (EDRDG) and other respective owners, and are used under their published licenses. See `dicts/docs/` for details.

## Contributing

Bug reports and pull requests are welcome. Please ensure new code keeps the formatter-friendly style (4 spaces, clang-format aware) and comes with regression coverage where possible.

## License

KaiwaLens is released under the MIT License. See [LICENSE](./LICENSE) for details.

```
Copyright (c) 2023-2026 Lavrentii Ivanov
```

If you redistribute binaries, remember to include the appropriate third-party notices for the libraries and datasets listed above.
