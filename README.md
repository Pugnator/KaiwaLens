[![Linux CI](https://github.com/Pugnator/KaiwaLens/actions/workflows/linux_build.yml/badge.svg)](https://github.com/Pugnator/KaiwaLens/actions/workflows/linux_build.yml)
[![Windows CI](https://github.com/Pugnator/KaiwaLens/actions/workflows/windows_build.yml/badge.svg)](https://github.com/Pugnator/KaiwaLens/actions/workflows/windows_build.yml)

# KaiwaLens

KaiwaLens is an experimental Japanese language companion that combines
dictionary tooling, morphology helpers, and an overlay-friendly GUI. The
project grew out of language-learning experiments and now bundles a C++20 core,
Lua automation hooks, a desktop app, and optional OCR pipelines via PaddleOCR.

## Feature highlights

- SQLite-backed corpus with compilers for JMdict, KANJIDIC, and JLPT frequency lists.
- Morphology services (inflection, stemming, conjugation checks) exposed through Lua.
- Dear ImGui + GLFW desktop application with clipboard capture, overlay widgets, and OCR preview.
- CLI utilities for scripted dictionary updates and regression tests.
- Optional PaddleOCR download step for local inference models.

## Repository layout

- `src/kaiwa_core/` – core engine (dictionaries, morphology, Unicode helpers, Lua bindings).
- `src/kaiwa_app/` – Windows GUI overlay, PaddleOCR integration, and auxiliary tools.
- `src/kaiwa_cli/` – command line client built on [CLI11](https://github.com/CLIUtils/CLI11).
- `dicts/` – build recipes and documentation for dictionary sources.
- `fonts/` – bundled UI fonts (Noto Sans JP).
- `tests/` – GoogleTest C++ suites plus Lua regression harnesses.

## Building KaiwaLens

### Prerequisites

- CMake **3.21** or newer.
- A C++20-capable toolchain (MSYS2 `ucrt64` GCC 12+/Clang 14+, or MSVC 2022).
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
| `KAIWA_LENS_WITH_TESTS` | `ON` (Linux) | Enable GoogleTest targets. |
| `KAIWA_APP_ENABLE_PPOCR` | `OFF` | Download PaddleOCR inference assets into `build/paddleocr/`. |

When `KAIWA_APP_ENABLE_PPOCR=ON`, the build fetches the PP-OCRv3 detector and recognizer checkpoints, the mobile classifier, and the shared vocabulary file. Downloads occur once per build directory using `cmake -P` helper scripts. Disable the flag for offline environments and stage the assets manually instead.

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

- [Lua 5.4.8](https://www.lua.org/) – MIT License.
- [Asio (standalone)](https://think-async.com/Asio) – Boost Software License 1.0.
- [libcurl](https://curl.se/libcurl/) – curl License, with [OpenSSL](https://www.openssl.org/) (Apache License 2.0/OpenSSL license).
- [libxml2](http://xmlsoft.org/) – MIT-like license.
- [SQLite3](https://www.sqlite.org/) (Public Domain) via [SQLiteCpp](https://github.com/SRombauts/SQLiteCpp) – MIT License.
- [yaml-cpp](https://github.com/jbeder/yaml-cpp) – MIT License.
- [rapidcsv](https://github.com/d99kris/rapidcsv) – BSD 3-Clause License.
- [readerwriterqueue](https://github.com/cameron314/readerwriterqueue) – Simplified BSD License.
- [Dear ImGui](https://github.com/ocornut/imgui) – MIT License.
- [GLFW](https://www.glfw.org/) – zlib/libpng License.
- [glad](https://github.com/Dav1dde/glad) – Public Domain/MIT.
- [CLI11](https://github.com/CLIUtils/CLI11) – BSD 3-Clause License (CLI client).
- [GoogleTest](https://github.com/google/googletest) – BSD 3-Clause License (test harnesses).
- [PaddleOCR](https://github.com/PaddlePaddle/PaddleOCR) & Paddle Inference – Apache License 2.0 (optional OCR assets).
- [Noto Sans JP](https://fonts.google.com/noto/specimen/Noto+Sans+JP) – SIL Open Font License 1.1.

Each library retains its own license; consult the `externals/` subdirectories for full texts. PaddleOCR model downloads are redistributed directly from the official CDN and remain under PaddlePaddle's licensing terms.

## Data sources

The dictionary pipeline relies on publicly available datasets, including JMdict, KANJIDIC, and JLPT frequency lists. Those corpora are copyright the Electronic Dictionary Research and Development Group (EDRDG) and other respective owners, and are used under their published licenses. See `dicts/docs/` for details.

## Contributing

Bug reports and pull requests are welcome. Please ensure new code keeps the formatter-friendly style (4 spaces, clang-format aware) and comes with regression coverage where possible.

## License

KaiwaLens is released under the MIT License. See [LICENSE](./LICENSE) for details.

```
Copyright (c) 2023-2025 Lavrentii Ivanov
```

If you redistribute binaries, remember to include the appropriate third-party notices for the libraries and datasets listed above.
