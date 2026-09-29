# Building KaiwaLens

Everything a developer needs. The [README](../README.md) is for people who want
to use KaiwaLens; this is for people who want to build it.

How the code is arranged, and the rules that keep the core free of UI, is in
[ARCHITECTURE.md](../ARCHITECTURE.md).

## What gets built

| Target | Platform | What it is |
| --- | --- | --- |
| `kaiwa_app` | Windows | **The product.** Translucent overlay: screen-capture OCR, hover-to-lookup, the reading strip, dictionary search, grammar analysis, Anki deck browser, settings. |
| `kaiwa_cli` | Windows, Linux | Scriptable access to the engine: tokenize, lemmatize, kana/romaji, dictionary updates, Lua automation, Anki push. |
| `kaiwa_core` | Windows, Linux | The shared engine. Dictionaries, morphology, Unicode, Lua bindings. No UI. |
| `kaiwa_bench` | Windows | Times the OCR path over a corpus of known screenshots and reports accuracy beside it. |

## Prerequisites

- CMake **3.21** or newer.
- A current C++ toolchain. MSYS2 `ucrt64` GCC is the shipping toolchain and
  builds everything. MSVC 2022 builds the engine, the CLI and the test suite;
  the ImGui shells, OCR and the installers have not been attempted there. See
  [MSVC-BUILD.md](MSVC-BUILD.md).
- Ninja, or another generator CMake supports.
- Git, Python 3.8+, and curl or wget if you are behind a proxy.

On Windows the repository expects the MSYS2 runtime DLLs on `PATH`. Linux
builds need development packages for OpenSSL, zlib and OpenGL/GLX.

## Configure and build

```shell
cmake -B build -G Ninja
cmake --build build --config Debug
```

### Options

All cache variables.

| Option | Default | Description |
| ------ | ------- | ----------- |
| `KAIWA_LENS_WITH_APP` | `ON` (Windows) | Build the ImGui desktop app. |
| `KAIWA_LENS_WITH_CMDTOOL` | `ON` | Build the CLI front-end. |
| `KAIWA_LENS_WITH_TESTS` | `ON` | Enable the GoogleTest targets. |
| `KAIWA_LENS_WITH_SERVER` | `ON` (Linux) | Build the Crow mini-app web server. |
| `KAIWA_WITH_PADDLEOCR` | `ON` (Windows) | Native OCR inference through ONNX Runtime. |

With `KAIWA_WITH_PADDLEOCR=ON` the build downloads ONNX Runtime, Paddle2ONNX
with protobuf, and the PP-OCR model checkpoints. Once per build directory. Turn
the flag off for offline environments and stage the assets by hand.

## Tests

```shell
python scripts/run_integration_tests.py
```

Useful arguments:

- `--skip-lua` / `--skip-cpp` — one side of the house only.
- `--lua-test <pattern>` — a subset of the Lua specs.
- `--build-dir <dir>` / `--config <cfg>` — reuse an existing tree.
- `--fresh-dict`, or `KAIWA_FORCE_DICT_RESET=1` — rebuild JMdict first.

The first Lua run downloads JMdict and rebuilds the corpus, so budget a few
minutes for it.

### When the suites run

Before a version, not before a commit (constitution 1.2.0).
`release_upload.cmd` runs them before it bumps the build number and stops
the release if one fails; nothing runs them on a commit or a push.

| Suite | Binary | Before a version | CI, on demand |
| --- | --- | :---: | :---: |
| C++ unit and corpus tests | `cpp_tests` | yes | Tests, Linux |
| OCR unit tests | `ocr_unit_tests` | yes | Linux |
| OCR smoke tests (needs the models) | `ocr_smoke_tests` | yes | Linux |
| Lua suites | CTest, from `tests/lua/suites.txt` | yes | Tests, Linux |
| **ImGui UI tests** | `kaiwa_ui_tests` | **by hand** | Linux (llvmpipe) |

`kaiwa_ui_tests` drives real ImGui windows and needs an OpenGL 3.3 core
context, which a hosted Windows runner does not have. It covers the word
card, the reading strip, the daily word run, the update prompt and the
welcome screens; run it by hand before a version that touches a window.

### Gates that run on every push

The ones that cost seconds and compile nothing (`format_check.yml`):

- `clang-format`, pinned to **21.1.0**. Match that version locally; the output
  differs between majors. Bump it here and in
  [CODE-STYLE.md](CODE-STYLE.md) together.
- `tools/record_call.py --check` — every non-trivial function carries
  `RECORD_CALL()`.
- `tools/check_platform_boundary.py` — nothing OS-specific outside
  `src/kaiwa_platform`.
- `tools/check_contrast.py` — every text/background pair in both themes against
  the 4.5:1 floor.
- `tools/check_imgui_frames.py` — a window must not open an ImGui frame, a host
  must open and close one.
- `tools/check_lang.py` — every phrase goes through the lookup and every
  character has a font.

## Releasing

`release_upload.cmd` does the whole thing in one command: run the checks and
the suites, then bump the build number and commit it, build the KaiwaLens
installer at that version, and upload it with its manifest (and the corpus,
unless told `nocorpus`). See [RELEASING.md](RELEASING.md).

## Repository layout

- `src/kaiwa_core/` — the engine. Dictionaries, morphology, Unicode helpers,
  Lua bindings. No UI, ever.
- `src/kaiwa_app/` — the Windows overlay, the OCR pipeline, the word card, the
  reading strip.
- `src/kaiwa_app/ui_tests/` — `kaiwa_ui_tests`, the interface tests: the
  application's windows hosted by imgui_test_engine.
- `src/kaiwa_cli/` — the command-line client, on
  [CLI11](https://github.com/CLIUtils/CLI11).
- `src/kaiwa_bench/` — the OCR benchmark.
- `src/llm/` — a llama.cpp wrapper. Parked, built by nothing.
- `src/kaiwa_updater/` — retired ZIP self-update helper, superseded by the
  in-app installer hand-off. Built by nothing.
- `dicts/` — build recipes and documentation for the dictionary sources.
- `fonts/` — the bundled fonts: Noto Sans JP, and `KaiwaFallback-Regular.ttf`
  for what it lacks, built by `tools/build_fallback_font.py` from the corpus
  (rerun it when the corpus gains new scripts; it downloads its Noto sources
  into `build/font-sources/`).
- `tests/` — GoogleTest suites and the Lua regression harnesses.
- `tools/` — the gates above, plus corpus measurement scripts.
- `specs/` — one directory per feature, each with its own spec and task list.

## Platform support

| Capability | Windows | Linux |
| ---------- | :-----: | :---: |
| Core engine and corpus | yes | yes |
| `kaiwa_cli` | yes | yes |
| Desktop overlay | yes | — |
| Screen-capture OCR | yes | — |
| Installer and auto-update | yes | — |
| Mini-app web server | — | yes |

Windows is the primary target, built with MSYS2 UCRT64 GCC. Linux is the target
for the CLI and the server. macOS has a developer build from source, not a
release (spec 028; see [macOS](#macos-a-developer-build) below).

## macOS: a developer build

KaiwaLens builds and runs on a Mac from source (spec 028). It is not a release:
no disk image, no notarization, no update check. Most platform services are
still arriving; `--log-session` names each one that is not ready and the task
that brings it.

```shell
xcode-select --install          # or the full Xcode
brew install cmake ninja openssl@3 libarchive nlohmann-json
git clone --recursive https://github.com/Pugnator/KaiwaLens.git
cd KaiwaLens
cmake --preset macos            # finds Homebrew's OpenSSL and libarchive itself
cmake --build --preset macos    # the first build also builds OpenCV: 15-25 minutes
```

The build gives `build/bin/kaiwa_app` and the tests, as on the other systems,
and `build/bin/KaiwaLens.app`: the program with its libraries, models and CA
bundle inside, signed, and checked (every library it loads is in the bundle,
and the signature verifies).

- `open build/bin/KaiwaLens.app` runs it from the build tree: its files stay in
  `build/bin`.
- Copied anywhere else (`/Applications`), it keeps its settings and data in
  `~/Library/Application Support/KaiwaLens`, its log in
  `~/Library/Logs/KaiwaLens`, and downloads in `~/Library/Caches/KaiwaLens`.

**Signing.** Without an identity the bundle is signed ad hoc: it runs, but
macOS treats every rebuild as a new program and asks for Screen Recording
again. To keep the permission, sign in to Xcode (Settings → Accounts) with a
free Apple ID, and let it create an "Apple Development" certificate. Then:

```shell
security find-identity -v -p codesigning     # the identity's name
cmake --preset macos -DKAIWA_CODESIGN_IDENTITY="Apple Development: Name (TEAMID)"
cmake --build --preset macos
```

The configure log names the identity it signs with.

**Tests.** `tools/macos_suites.sh` builds and runs what the Windows and Linux
jobs run: `cpp_tests`, the OCR suites, the dictionary-free Lua suites, the
platform-boundary check and the bundle's signature. It runs on the Mac only;
no macOS job runs on GitHub.

## Third-party libraries

Each retains its own licence. Full texts are under `externals/` and in the
submodule roots; the user-facing acknowledgements are in
[THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md).

**Core and networking** — [Lua 5.4.8](https://www.lua.org/) (MIT, downloaded at
build time), [Asio](https://think-async.com/Asio) (BSL-1.0),
[libcurl](https://curl.se/libcurl/) (curl licence),
[OpenSSL](https://www.openssl.org/) (Apache-2.0),
[libxml2](http://xmlsoft.org/) (MIT), [SQLite3](https://www.sqlite.org/)
(public domain) via [SQLiteCpp](https://github.com/SRombauts/SQLiteCpp) (MIT),
[yaml-cpp](https://github.com/jbeder/yaml-cpp) (MIT),
[rapidcsv](https://github.com/d99kris/rapidcsv) (BSD-3),
[libarchive](https://www.libarchive.org/) (BSD-2),
[picosha2](https://github.com/okdshin/PicoSHA2) (MIT),
[TinyLog](https://github.com/Pugnator/TinyLog) (MIT).

**GUI** — [Dear ImGui](https://github.com/ocornut/imgui) (MIT),
[GLFW](https://www.glfw.org/) (zlib),
[glad](https://github.com/Dav1dde/glad) (public domain / MIT),
[FreeType](https://freetype.org/) (FreeType License; submodule, built
statically with no optional dependencies - ImGui's font rasteriser),
[readerwriterqueue](https://github.com/cameron314/readerwriterqueue) (BSD-2).

**OCR** — [PaddleOCR](https://github.com/PaddlePaddle/PaddleOCR) (Apache-2.0,
model weights), [ONNX Runtime](https://github.com/microsoft/onnxruntime) (MIT),
[Paddle2ONNX](https://github.com/PaddlePaddle/Paddle2ONNX) (Apache-2.0),
[protobuf](https://github.com/protocolbuffers/protobuf) (BSD-3),
[OpenCV](https://opencv.org/) (Apache-2.0). The OpenCV dependency is the
largest in the tree and
[spec 019](../specs/019-opencv-free-ocr/spec.md) is the plan to remove it.

**Server** — [Crow](https://github.com/CrowCpp/Crow) (BSD-3),
[llama.cpp](https://github.com/ggerganov/llama.cpp) (MIT, submodule, not built).

**CLI and testing** — [CLI11](https://github.com/CLIUtils/CLI11) (BSD-3),
[GoogleTest](https://github.com/google/googletest) (BSD-3),
[LuaUnit](https://github.com/bluebird75/luaunit) (BSD-2).

**Fonts** — [Noto Sans JP](https://fonts.google.com/noto/specimen/Noto+Sans+JP)
and the Noto families merged into the fallback font (SIL OFL 1.1,
`fonts/OFL.txt`; parts listed in `fonts/KaiwaFallback-SOURCES.txt`).

Build-time downloads carry their own terms. PaddleOCR models are redistributed
from the official CDN under PaddlePaddle's licensing.

## Contributing

Bug reports and pull requests are welcome. Keep the formatter-friendly style
(four spaces, Allman braces, clang-format aware) and bring regression coverage
with new code. If a decision is not obvious from the code, say why in a comment
rather than in a commit nobody will read again.
