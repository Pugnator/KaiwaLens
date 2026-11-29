# Building KaiwaLens

Everything a developer needs. The [README](../README.md) is for people who want
to use KaiwaLens; this is for people who want to build it.

How the code is arranged, and the rules that keep the core free of UI, is in
[ARCHITECTURE.md](../ARCHITECTURE.md).

## What gets built

| Target | Platform | What it is |
| --- | --- | --- |
| `kaiwa_app` | Windows, Linux, macOS | **The product.** Translucent overlay: screen-capture OCR, hover-to-lookup, the reading strip, dictionary search, grammar analysis, Anki deck browser, settings. |
| `kaiwa_cli` | Windows, Linux, macOS | The engine from the shell and from other programs (`docs/ENGINE-CLI.md`): split, analyse, lemmatize, explain a form, grammar patterns, conjugation, dictionary and example lookup, as text or JSON, and `serve` for a program that keeps one process; kana/romaji/kiriji, dictionary and corpus updates, Lua automation, Anki, and the batch tools (sentence search, the reader corpus, similar-kanji packs). `kaiwa_cli --help` lists them. |
| `kaiwa_core` | Windows, Linux, macOS | The shared engine. Dictionaries, morphology, Unicode, Lua bindings. No UI. |
| `kaiwa_platform` | Windows, Linux, macOS | The operating-system services behind one boundary: capture, hotkeys, overlay, tray, locations, speech (spec 026). |
| `kaiwa_bench` | Windows, Linux | Times the OCR path over a corpus of known screenshots and reports accuracy beside it. |
| `kaiwa_ui_tests` | Windows, Linux | The interface tests: the application's windows hosted by imgui_test_engine. |
| `kaiwa_deb` | Linux | The `.deb` for Ubuntu 26.04 (spec 026 T106): `cmake/deb.cmake`. |
| `BuildInstaller` | Windows | The Inno Setup installer. |
| `BuildMSIX` | Windows | Unsigned SDK-validated package candidate; see [MSIX.md](MSIX.md). |
| `KaiwaLens.app` | macOS | The signed developer bundle (spec 028), built with `kaiwa_app`. |

## Prerequisites

- CMake **3.21** or newer.
- A current C++ toolchain. On Windows that is MSVC 2022: the `msvc-full`
  preset is the shipping toolchain, for developer builds and releases alike,
  in `build` ([MSVC-BUILD.md](MSVC-BUILD.md); verification in spec
  063, the switch in [windows_build_decisions.md](windows_build_decisions.md),
  004). MSYS2 `ucrt64` GCC still builds everything, as the `ucrt64` preset in
  `build`; the CI workflows build it.
- Ninja, or another generator CMake supports.
- Git, Python 3.8+, and curl or wget if you are behind a proxy.

Native MSVC uses vcpkg; the GCC Windows build uses MSYS2. Linux and
macOS are in their own sections below.

## Configure and build

On Windows, from PowerShell or cmd:

```shell
tools/win_build.bat              # tools/msvc_build.ps1: the app and the CLI in build
tools/win_build.bat -Configure   # reconfigure first
```

The wrapper enters Visual Studio's x64 developer environment itself. GCC, from
an MSYS2 UCRT64 shell:

```shell
cmake --preset ucrt64
cmake --build build
```

### Options

All cache variables.

| Option | Default | Description |
| ------ | ------- | ----------- |
| `KAIWA_LENS_WITH_APP` | `ON` (desktop) | Build the ImGui desktop app. |
| `KAIWA_LENS_WITH_CMDTOOL` | `ON` | Build the CLI front-end. |
| `KAIWA_LENS_WITH_TESTS` | `ON` | Enable the GoogleTest targets and the interface-test host. |
| `KAIWA_WITH_PADDLEOCR` | `ON` (desktop) | Native OCR inference through ONNX Runtime. |
| `KAIWA_WITH_DIRECTML` | `OFF` (`ON` in `msvc-full`) | Windows DirectML provider: OCR on any Direct3D 12 GPU. Builds ONNX Runtime from source; see "GPU on Windows" below. |
| `KAIWA_WITH_OPENVINO` | `OFF` | Experimental Linux OpenVINO provider (Intel CPU and integrated GPU); builds ONNX Runtime from source. |
| `KAIWA_WITH_COREML` | `OFF` | Experimental macOS CoreML provider (requires an ONNX Runtime package built with CoreML). |
| `KAIWA_REQUIRE_OCR` | `OFF` | Fail the configure when OCR cannot be built. Release builds and CI set it, so a package can never ship an application that cannot read. |
| `KAIWA_LENS_WITH_INSTALLER` | `ON` (Windows) | Build the Inno Setup installer target. |
| `KAIWA_PROFILING` | `ON` | Record per-call-site timing (`RECORD_CALL`). |
| `KAIWA_TELEMETRY` | `OFF` (always on in Debug) | Process telemetry: CPU, memory, handles, threads, GDI/USER objects and GPU, read through PDH on Windows once a second into `telemetry.csv` beside `log.txt`, with a `[telemetry]` line in the log every 30 s and the run's peaks at exit. `ON` adds it to a Release build being measured. Behind the `KAIWA_TELEMETRY` define, so a learner's build has none of it; Linux and macOS have no reader yet. |
| `KAIWA_USE_CCACHE` | `ON` | Use ccache when it is installed. |
| `KAIWA_WERROR` | `OFF` | Warnings in in-house code are errors. CI and the release builds set it. |
| `KAIWA_RELEASE` | `OFF` | `ON` builds the version `src/kaiwa_core/VERSION.txt` names as released; `OFF` builds `<version>-dev`, which is never offered an update. `tools/release_upload.cmd` passes `ON`. |
| `KAIWA_CODESIGN_IDENTITY` | ad hoc | macOS: the signing identity for `KaiwaLens.app`. |
| `KAIWA_WITH_ASR` | `OFF` | Build `kaiwa_asr`, the speech helper (spec 065). See "Speech helper" below. |

"Desktop" is Windows, Linux and macOS. With `KAIWA_WITH_PADDLEOCR=ON` the build
downloads ONNX Runtime and the PP-OCR models, once per build directory. The
models are release assets of this repository; while it is private, the
download needs a GitHub token in `GH_TOKEN`. Turn the flag off for offline
environments and stage the assets by hand. The Lua 5.4.8 tarball is checked
against its pinned SHA-256; the identical file is also Ubuntu's
`lua5.4_5.4.8.orig.tar.gz`, if lua.org cannot be reached.

**GPU on Windows.** `KAIWA_WITH_DIRECTML=ON` (the `msvc-full` preset sets
it) builds ONNX Runtime 1.28.2 from source with the DirectML provider
(`tools/build_onnxruntime_windows.ps1`, about an hour on four cores, once):
Microsoft's DirectML package stops at 1.24.4, and Hear runs sherpa-onnx on the
application's own `onnxruntime.dll`, which asks for API 28 and refuses 1.24.
The source and its build live in `%LOCALAPPDATA%\kaiwa-ort` (or
`KAIWA_ORT_WORK`), outside the repository; the staged result is kept there, so
another build tree copies it in seconds. The build uses the newest Visual
Studio 2022 toolset, at least 14.40 (the provider does not compile on 14.38),
and runs without MSYS2 in its environment. `DirectML.dll` 1.15.4 ships beside
`onnxruntime.dll` with its licence in `licenses/directml`; Windows' own copy in
System32 is too old. An existing build tree needs `-DKAIWA_WITH_DIRECTML=ON`
once, since a preset reaches only a fresh cache. Settings then offers Auto
(the default), CPU and GPU. `DirectMlMatchesCpu` in the OCR smoke tests checks
the GPU reads the same text as the CPU, and that Auto keeps a small image on
the CPU.

With `KAIWA_WITH_ASR` as well, Hear's sherpa-onnx is built from source on that
same runtime (`tools/build_sherpa_onnx_windows.ps1`, a few minutes, once; kept
in `%LOCALAPPDATA%\kaiwa-sherpa` or `KAIWA_SHERPA_WORK`) with
`tools/patches/sherpa-onnx-1.13.8-directml.patch`, since the prebuilt library
has no DirectML; a changed patch is built again by itself. Settings > Hear
then offers Auto, CPU and GPU (`asr.execution_provider`); the GPU uses the
model's GPU form, `reazonspeech-k2-v2-gpu`, downloaded on first use. Why and
what it measured: `docs/asr_design_decisions.md` 007.

Measured 2026-10-20 on a GTX 1650 SUPER (`kaiwa_bench`, 4 threads, two
alternating rounds; the PC was busy, so the times are comparative):

| | Microsoft 1.28.2, CPU | source 1.28.2, CPU | source 1.28.2, DirectML |
| --- | --- | --- | --- |
| Built-in corpus, recognised text | reference | identical | identical |
| `article_dense` (a full page), p50 | 691 ms | 682 ms | 273 ms |
| `subtitle_line`, p50 | 156 ms | 124 ms | 140 ms |
| Video subtitle cues (75), text | reference | identical | identical |
| Video cues, median p50 per video | 160-181 ms | 165-176 ms | 199-279 ms |
| Hear, 75 subtitle-aligned cues | CER 72.67 %, 36.7 s | identical errors on 75 of 75, 33.8 s | (Hear runs on the CPU) |

The GPU pays off on large captures and costs a little on small subtitle crops.

Auto sends each capture where it is faster; GPU sends everything to the GPU,
CPU nothing. Without a GPU provider in the runtime, Settings shows no choice
and Auto is the CPU. DirectML costs tens
of milliseconds per Run on top of the work, so the engine loads the models on
both devices and sends a stage to the GPU only when it holds enough work to
repay that: a detection pass whose input is at least 250,000 pixels, and
recognition whose lines add up to at least 1,500 columns at the model's
height. On the GPU the lines go six to a Run; on the CPU one at a time, since
padding a line to its batch's width costs real work there. The GPU pair runs
on one CPU thread without spinning: with a full pool of its own, the captures
left on the CPU ran a third slower than with no GPU loaded. The thresholds are
`kAutoMinDetPixels` and `kAutoMinRecColumns` in `paddleocr_engine.cc`;
`kaiwa_bench --provider auto` uses them, `--gpu-min-det-pixels N
--gpu-min-rec-columns N` overrides them (0 sends everything to the GPU), and
its second table says where each case ran.
Measured 2026-10-20, same GPU, sum of the five built-in cases' p50 (the PC was
busy; the order holds, the figures move by a fifth between rounds):

| | CPU | GPU | Auto |
| --- | --- | --- | --- |
| Built-in corpus, sum of p50 | 2920 ms | 1371 ms | 967 ms |
| Video cues left on the CPU (33 of 50), median p50 | 190-201 ms | | 182-186 ms |
| Video cues sent to the GPU (17 of 50), median p50 | 330-395 ms | | 171-186 ms |

Recognised text is the CPU's wherever a capture stays on the CPU. On the GPU,
two of the 50 cues, both crowded gameplay frames, read a character or three
differently, one better and one worse; batched, `large_text` reads "ニュース"
without the stray "2", though by size its recognition stays on the CPU and
keeps it. On macOS (CoreML) and Linux (OpenVINO) Auto uses the same sizes,
not yet measured there.

## Tests

```shell
python tools/run_integration_tests.py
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
`tools/release_upload.cmd` runs them before it tags the version and stops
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
- `tools/check_platform_boundary.py --enforce` — nothing OS-specific outside
  `src/kaiwa_platform`. Enforcing since 2026-09-30, when the count reached
  zero (spec 026 T089).
- `tools/check_contrast.py` — every text/background pair in both themes against
  the 4.5:1 floor.
- `tools/check_imgui_frames.py` — a window must not open an ImGui frame, a host
  must open and close one.
- `tools/check_lang.py` — every phrase goes through the lookup and every
  character has a font.

## Releasing

`tools/release_upload.cmd` does the whole thing in one command: run the checks and
the suites, then tag the version `VERSION.txt` names, build the Windows
installer and the Linux `.deb` at that version, and upload them with their
manifests (and the corpus, unless told `nocorpus`). The GitHub release is a
copy of what kaiwalens.org then offers, made by the `release.yml` workflow on
demand. See [RELEASING.md](RELEASING.md).

## Repository layout

- `src/kaiwa_core/` — the engine. Dictionaries, morphology, Unicode helpers,
  Lua bindings. No UI, ever.
- `src/kaiwa_app/` — the overlay, the OCR pipeline, the word card, the reading
  strip, the interface text (`lang/`).
- `src/kaiwa_platform/` — the operating-system services: `win32/`, `linux/`,
  `macos/`, `posix/` and what they share in `common/` (spec 026).
- `src/kaiwa_app/ui_tests/` — `kaiwa_ui_tests`, the interface tests: the
  application's windows hosted by imgui_test_engine.
- `src/kaiwa_cli/` — the command-line client, on
  [CLI11](https://github.com/CLIUtils/CLI11).
- `src/kaiwa_bench/` — the OCR benchmark.
- `packaging/linux/` — the `.deb`'s control file, desktop entry, AppStream
  metadata, and the container build and smoke test.
- `installer/` — the Inno Setup script for Windows.
- `site/` — kaiwalens.org's home page.
- `dicts/` — build recipes and documentation for the dictionary sources.
- `fonts/` — the bundled fonts: Noto Sans JP, and `KaiwaFallback-Regular.ttf`
  for what it lacks, built by `tools/build_fallback_font.py` from the corpus
  (rerun it when the corpus gains new scripts; it downloads its Noto sources
  into `build/font-sources/`).
- `tests/` — GoogleTest suites and the Lua regression harnesses.
- `tools/` — the gates above, plus corpus measurement scripts.
- `specs/` — one directory per feature, each with its own spec and task list.

## Platform support

| Capability | Windows | Linux | macOS |
| ---------- | :-----: | :---: | :---: |
| Core engine and corpus | yes | yes | yes |
| `kaiwa_cli` | yes | yes | yes |
| Desktop overlay | yes | yes (X11, and Wayland through XWayland) | developer build |
| Screen-capture OCR | yes | yes (X11; Wayland through the portal) | developer build |
| Package | installer | `.deb` for Ubuntu 26.04 | none |
| The program updates itself | yes | no: a new package | no |
| Speech, clipboard, screen lock | yes | not yet | not yet |

Windows is the primary target, built with MSVC 2022. Linux is released
as the `.deb` (spec 026; see [Linux](#linux) below). macOS has a developer build
from source, not a release (spec 028; see [macOS](#macos-a-developer-build)
below).

## Linux

The supported system is Ubuntu 26.04 LTS, and packages are built on it: in the
`ubuntu:26.04` container, as `linux.yml` and `tools/release_upload.cmd` build them.
Other distributions are best effort. On Ubuntu 26.04:

```shell
sudo apt install git ca-certificates
git clone --recursive https://github.com/Pugnator/KaiwaLens.git
cd KaiwaLens
packaging/linux/install_deps.sh       # the build, the tests and the .deb
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DKAIWA_WERROR=ON
cmake --build build --target KaiwaCPP_tests KAIWA_CLI KAIWA_APP KAIWA_UI_TESTS platform_linux_tests
cmake --build build --target kaiwa_deb      # build/kaiwalens_<version>_amd64.deb
```

The packages are listed once, in `packaging/linux/ubuntu-26.04.packages`, in
groups: `base`, `gcc`, `clang`, `libs`, `test`, `package`, `cppcheck`.
`install_deps.sh` installs the groups it is given (with none, everything above
needs), and `install_deps.sh --list <groups>` prints them. CI and the release
container install through it too, so a package added there is added everywhere.
CMake only finds these; it never installs anything.

The package is built exactly as a release builds it with
`packaging/linux/build_deb_in_container.sh`, in the image
`packaging/linux/Dockerfile` makes from the same list, and checked on a clean
system with `packaging/linux/smoke_deb.sh` (install, start, quit, remove).

The tests that need a display or a session bus run only on ones the run owns
(constitution, automation safety):

```shell
KAIWA_PRIVATE_X_DISPLAY=1 KAIWA_PRIVATE_BUS=1 dbus-run-session -- \
  xvfb-run -a -s "-screen 0 1920x1080x24" ./build/bin/platform_linux_tests
LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a -s "-screen 0 1920x1080x24" \
  ./build/bin/kaiwa_ui_tests --corpus <corpus.db3>
```

`kaiwa_ui_tests` needs a corpus with JMdict and exits 77 without one.

**OpenVINO (experimental).** On a machine with an Intel CPU or integrated GPU,
`-DKAIWA_WITH_OPENVINO=ON` builds ONNX Runtime 1.28.2 from source with its
OpenVINO provider (`tools/build_onnxruntime_linux.sh`, 20-60 minutes, once;
the result stays in `build/externals/onnxruntime`), because Microsoft's Linux
archive has none. It needs the OpenVINO toolkit installed (its `setupvars.sh`
under `/opt/intel/openvino*`, or `INTEL_OPENVINO_DIR` set) and Python 3.10+.
The settings then offer `GPU (experimental)`, which runs on `AUTO:GPU,CPU`
and falls back to the CPU provider when OpenVINO is absent at run time. The
runtime needs the OpenVINO libraries on the loader path (`setupvars.sh`).
`OpenVinoMatchesCpu` in the OCR smoke tests checks it reads the same text as
the CPU, and skips without the provider. The GPU also needs the compute
runtime (`sudo apt install intel-opencl-icd libze-intel-gpu1 libze1`).

Measured 2026-10-20 (i7-10510U with its UHD iGPU, `kaiwa_bench`, 4 threads,
10 iterations), it is **not faster than the CPU** and is not a recommendation:

| case (max side) | CPU OCR p50 | OpenVINO OCR p50 | CER CPU / OpenVINO |
|---|---|---|---|
| `subtitle_line` (320) | 66 ms | 162 ms (p95 4.5 s) | 0% / 0% |
| `large_text` (960) | 1149 ms | 1516 ms (p95 7.6 s) | 4% / 32% |
| `article_dense` (960) | 1157 ms | 1092 ms (p95 5.3 s) | 0% / 0% |

The p95 spikes are the first run at each new input size; `large_text` also
lost a region. Treat it as a way to try the provider, not a default.

## macOS: a developer build

KaiwaLens builds and runs on a Mac from source (spec 028). It is not a release:
no disk image, no notarization, no update check. It targets the macOS it is
built on, because the Homebrew libraries it bundles are built for that macOS:
the app runs there and on later versions, not earlier. Most platform services are
still arriving; `--log-session` names each one that is not ready and the task
that brings it.

```shell
xcode-select --install          # or the full Xcode
brew install cmake ninja openssl@3 libarchive nlohmann-json llvm   # llvm: clang-tidy, for the suites
git clone --recursive https://github.com/Pugnator/KaiwaLens.git
cd KaiwaLens
cmake --preset macos            # finds Homebrew's OpenSSL and libarchive itself
cmake --build --preset macos
```

The macOS settings expose `CoreML (experimental)` when selected. It uses the
CoreML execution provider of the ONNX Runtime package and falls back to CPU
if that provider is absent. Apple Silicon downloads Microsoft's arm64 archive.

**Intel Macs.** Microsoft publishes no Intel archive, so configure with
`-DKAIWA_WITH_COREML=ON` and the build compiles ONNX Runtime 1.28.2 from
source with `--use_coreml` (`tools/build_onnxruntime_macos.sh`, 20-60 minutes,
once; the result stays in `build/.../externals/onnxruntime`). It needs
Xcode, Python 3.10+ (`brew install python@3.11`) and CMake. CoreML on Intel runs on the CPU and GPU; there is
no Neural Engine. A universal2 build is not supported.

**One toolchain, not two.** The compiler, the linker and the SDK must come
from the same Xcode or the same Command Line Tools. Homebrew's installer
can bring Command Line Tools newer than the Xcode in `/Applications`, and
then the SDK the build finds is the newer one while the linker is Xcode's:
the first Apple Silicon build (Xcode 26.6, Command Line Tools 27) stopped
in `project()` with `ld: tapi error: malformed file ... unknown
architecture arm64e.x1-macos`. It matters only while Xcode is older than
the Command Line Tools: with the same version of both (Xcode 27 and its
tools, on the same Mac, 2026-10-07) there is nothing to set. Until then,
update Xcode, or build with the tools alone - `export
DEVELOPER_DIR=/Library/Developer/CommandLineTools` for the shell, or
`sudo xcode-select -s /Library/Developer/CommandLineTools` for good.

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

Without an Apple ID, a local self-signed certificate does the same job on one
Mac (2026-10-14): Keychain Access → Certificate Assistant → Create a
Certificate, Identity Type "Self Signed Root", Certificate Type "Code
Signing", named for instance "KaiwaLens Local"; or by script with `openssl req
-x509` (extendedKeyUsage `codeSigning`), `security import` into the login
keychain and `security add-trusted-cert -r trustRoot -p codeSign` (asks for
the password once). Pass its name as `KAIWA_CODESIGN_IDENTITY`. The app's
designated requirement is then its identifier plus that certificate, which
does not change with a rebuild; grant Screen Recording once, after removing any
entry made for an earlier ad hoc build, which no longer matches.

**Tests.** `tools/macos_suites.sh` builds and runs what the Windows and Linux
jobs run: `cpp_tests`, the OCR suites, the dictionary-free Lua suites, the
platform-boundary check and the bundle's signature. It runs on the Mac only;
no macOS job runs on GitHub.

## macOS: the disk image

One `KaiwaLens.app` for Apple Silicon and Intel, macOS 15 and later, in a
`.dmg` with the usual Applications link (owner, 2026-10-07):

```shell
tools/macos_dmg.sh   # build-macos-release/KaiwaLens-<version>-macos.dmg and its .sha256
```

It uses the `macos-release` preset, a separate build directory. Homebrew's
libraries are built for the Mac they are installed on, so the release finds
none of them (the preset ignores Homebrew's prefixes) and builds its own:
OpenSSL 3.5 and libarchive, universal and static
(`cmake/macos/release_deps.cmake`). ONNX
Runtime is Microsoft's universal2 archive; nlohmann-json is headers only, so
Homebrew's copy serves both. The first run takes about 40 minutes; later runs
reuse what is under `build-macos-release/vendored-*`.

The script stops before making the image if any file in the bundle lacks
an architecture, needs a macOS newer than 15.0, or names a Homebrew path.
It warns when the OCR models are missing: they come from the private
release (`gh auth login` first), and without them OCR is off.

**Not yet for the public.** The app is signed ad hoc and not notarized, so
macOS refuses a copy downloaded from the site until it is allowed in System
Settings > Privacy & Security > Open Anyway. That needs a paid Apple
Developer membership: a Developer ID signature with the hardened runtime,
then notarization and stapling.

## Speech recognition (specs 065 and 066)

Hear turns what a program says into subtitle lines inside KaiwaLens: the
recognizer (`src/kaiwa_asr`, built as the library `kaiwa_asr_core`) is linked
into the application, which loads the model on a thread of its own and feeds it
the program's sound. It runs on sherpa-onnx's C library and the application's
own ONNX Runtime (Microsoft's 1.28.2; sherpa's runtime, a different build of
the same version, is not copied beside the application). `KAIWA_WITH_ASR` is
off by default and on in the shipping presets; a build without it says so when
Hear is used. `kaiwa_asr`, the same library behind a stdin/stdout program, is
what the bench and its contract test run; it keeps sherpa's own runtime in
`bin/asr` and is not shipped.

```text
cmake --preset macos-asr                 # or -DKAIWA_WITH_ASR=ON on any preset (msvc-asr on Windows)
cmake --build build --target kaiwa_asr
cmake -DKAIWA_ASR_MODEL=reazonspeech-k2-v2 -DKAIWA_ASR_DEST=build/models/asr -P cmake/asr_models.cmake
```

sherpa-onnx's prebuilt shared library is downloaded per platform and pinned by
SHA-256 (`cmake/sherpa_onnx.cmake`); models are fetched from their upstream
release, pinned in `cmake/asr_models/<name>.cmake` and in each model's
`src/kaiwa_asr/models/<name>/model.json`, and are never bundled. Four are
defined: `reazonspeech-k2-v2`, `sensevoice-small` (and `-noitn`),
`parakeet-tdt-ctc-ja`, `nemotron-3.5-streaming`. `kaiwa_asr` can also be built
alone: `cmake -S src/kaiwa_asr -B build-asr -G Ninja -DCMAKE_PREFIX_PATH=/opt/homebrew`.

The bench that measures them is `tools/asr_bench/` (its README); the contract
is `specs/065-speech-subtitles/contracts/kaiwa-asr.md`. Hear is switched on by
its hotkey, which asks to download the model on first use (Settings > Hear
shows it too); `asr.model` names the model folder under `models/asr/`.
`tests/cpp/asr/tst_inprocess.cc` (`asr_inprocess_tests`, with
`KAIWA_ASR_MODEL` naming a downloaded model) checks the real model in the
application's own configuration.

Hearing, per system (`specs/065-speech-subtitles/results/hearing.md`):

- macOS: ScreenCaptureKit, filtered to the one application; needs Screen
  Recording.
- Windows: WASAPI process loopback (Windows 10 2004 or later), the found
  process and its children; no permission. On Windows the helper builds
  with `msvc-asr` (`build-msvc-asr`).
- Linux: not available. PipeWire could hear one application, but under the
  default Wayland session nothing turns the watched window into a process;
  hearing says `hearing.unsupported` and Watch reads the screen alone.

## Windows, cross-compiled from macOS or Linux

The Windows build without Windows (owner, 2026-10-07): mingw-w64's GCC,
which targets UCRT as MSYS2's UCRT64 does, and MSYS2's own UCRT64 packages
for the libraries the Windows build takes from its prefix.

```shell
brew install mingw-w64                                  # GCC for x86_64-w64-mingw32
python3 tools/msys2_sysroot.py install build-win64/sysroot
cmake --preset win64-cross
cmake --build --preset win64-cross
```

- `tools/msys2-ucrt64.lock` names each package and its SHA-256, so a build
  takes the same libraries until `tools/msys2_sysroot.py lock` renews it
  against MSYS2's index. The compiler's runtime (libstdc++, libgcc_s,
  winpthread) is the cross compiler's own.
- The Lua rules are compiled to bytecode by a `luac` built for the machine
  doing the build (`cmake/lua.cmake`); the bytecode is the same.
- OCR is in: it needs only ONNX Runtime, from Microsoft's win-x64 archive.
  curl is built without brotli, IDN, HTTP/2 and SSH, which the MSYS2
  prefix happened to offer it.
- Running the tests and building the installer need Wine (and, on Apple
  Silicon, Rosetta). `tools/check_shipped_dlls.py build-win64` checks the
  DLLs with mingw-w64's `objdump` first on `PATH`.

## Third-party libraries

Each retains its own licence. Full texts are under `externals/` and in the
submodule roots; the user-facing acknowledgements are in
[THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md).

**Core and networking** — [Lua 5.4.8](https://www.lua.org/) (MIT, downloaded at
build time), [libcurl](https://curl.se/libcurl/) (curl licence),
[OpenSSL](https://www.openssl.org/) (Apache-2.0),
[libxml2](http://xmlsoft.org/) (MIT), [SQLite3](https://www.sqlite.org/)
(public domain) via [SQLiteCpp](https://github.com/SRombauts/SQLiteCpp) (MIT),
[yaml-cpp](https://github.com/jbeder/yaml-cpp) (MIT),
[rapidcsv](https://github.com/d99kris/rapidcsv) (BSD-3),
[libarchive](https://www.libarchive.org/) (BSD-2) with bzip2 and zlib,
[nlohmann/json](https://github.com/nlohmann/json) (MIT),
[MeCab](https://taku910.github.io/mecab/) (BSD-3, vendored),
[picosha2](https://github.com/okdshin/PicoSHA2) (MIT),
[TinyLog](https://github.com/Pugnator/TinyLog) (MIT).

**GUI** — [Dear ImGui](https://github.com/ocornut/imgui) (MIT),
[GLFW](https://www.glfw.org/) (zlib),
[glad](https://github.com/Dav1dde/glad) (public domain / MIT),
[FreeType](https://freetype.org/) (FreeType License; submodule, built
statically with no optional dependencies - ImGui's font rasteriser),
[readerwriterqueue](https://github.com/cameron314/readerwriterqueue) (BSD-2).

**OCR** — [PaddleOCR](https://github.com/PaddlePaddle/PaddleOCR) (Apache-2.0,
model weights, converted to ONNX once by `tools/convert_ppocrv5_models.sh`),
[ONNX Runtime](https://github.com/microsoft/onnxruntime) (MIT). OpenCV was
the largest dependency in the tree until 2026-10-07, when the last of what the
OCR path used of it was written into the tree
([spec 019](../specs/019-opencv-free-ocr/spec.md)); nothing builds or links it now.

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
