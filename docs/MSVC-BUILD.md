# Building with MSVC

Status: **the engine, the CLI and the test suite build and pass under MSVC**
(2026-09-08, #381). The shipping toolchain is still MSYS2 UCRT64 GCC and
nothing here changes that; what changed is that "failed miserably" is no
longer the last word.

| | MSVC 14.36 | UCRT64 GCC 16.2 |
|---|---|---|
| `kaiwa_core.dll` | builds (3.0 MB) | builds |
| `kaiwa_cli.exe` | builds | builds |
| `cpp_tests.exe` | **652 of 736 executed, 0 failures** | 652 of 737, 0 failures |
| ImGui shells, OCR, installer | not attempted | build |

The one-test difference is MeCab, which the `msvc` preset disables. The
corpus-backed tests skip on both for want of a 900 MB corpus.

Worth knowing before reading further: **none of the errors along the way was
an MSVC quirk needing a workaround.** Every one was a latent defect or an
unstated assumption that GCC happened to tolerate — misplaced export markers,
declarations disagreeing with their definitions about linkage, a download
nobody verified, dependencies found only through MSYS2's implicit search
paths, an implicit source encoding, a header lying about how a library was
built, and a dangling pointer in a test. Two of them would have reached users.

## Why bother

Recorded on #381, in short: Windows APIs are becoming the feature set (SAPI
speech already hit a MinGW gap — no `sphelper.h`), the one prebuilt dependency
we ship is MSVC-built (`onnxruntime.dll`, which is why `cmake/vcruntime.cmake`
exists to bundle the MSVC runtime beside it), and anything WinRT-flavoured
does not build under MinGW at all.

## What you need

| | |
|---|---|
| Visual Studio 2022 | with **Desktop development with C++** (MSVC v143 toolset + a Windows SDK) |
| CMake ≥ 3.21 | the one in VS is fine, or MSYS2's |
| Ninja | ships with VS; `ninja.exe` from MSYS2 also works |
| Python 3.8+ | for `tools/gen_embedded.py` |
| vcpkg | for OpenSSL, libarchive, bzip2 and nlohmann-json |

Set up vcpkg once, **outside any synced folder**:

```powershell
git clone https://github.com/microsoft/vcpkg C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat -disableMetrics
[Environment]::SetEnvironmentVariable('VCPKG_ROOT', 'C:\vcpkg', 'User')
```

`vcpkg.json` in the repository root is a manifest, so the dependencies are
built on the first configure — budget ~20 minutes for that once.

## Configure and build

From a **Developer PowerShell for VS 2022** (so the toolset is on `PATH`):

```powershell
cmake --preset msvc
cmake --build --preset msvc-core
```

The `msvc` preset deliberately builds a subset (`CMakePresets.json`):

| Setting | Why |
|---|---|
| `KAIWA_WITH_PADDLEOCR=OFF` | OpenCV and ONNX Runtime are a second problem; get the engine compiling first |
| `KAIWA_VENDOR_OPENCV=OFF` | nothing to vendor with OCR off |
| `KAIWA_WITH_MECAB=OFF` | the vendored MeCab engine has only a GCC arm in `cmake/mecab.cmake` |
| `KAIWA_LENS_WITH_APP=OFF` | the ImGui shells pull in the whole Win32 surface; they come last |
| `KAIWA_LENS_WITH_INSTALLER=OFF` | Inno Setup packages a GCC build's DLLs |
| `KAIWA_USE_CCACHE=OFF` | the only ccache on the machine is MSYS2's, built for GCC |
| `CURL_BROTLI`, `CURL_ZSTD`, `USE_NGHTTP2`, `USE_LIBIDN2`, `CURL_USE_LIBSSH2` all `OFF` | see below |

### MSYS2 must not be on PATH, and curl is why

The vendored curl finds its optional dependencies — brotli, zstd, nghttp2,
libidn2, libssh2 — with `pkg_check_modules`. On a machine that also has MSYS2,
`pkg-config` is MSYS2's, and it answers with `C:/msys64/ucrt64/include`. Those
paths land in curl's compile flags, `cl.exe` reads MinGW's `corecrt.h` and
`winnt.h`, and the build dies with

```
winnt.h(144): fatal error C1189: #error: No supported target architecture.
```

which names the symptom and hides the cause entirely.

Two defences, because one is not enough:

1. **Strip `msys64` from `PATH`** before anything MSVC runs. A Developer
   PowerShell does not do this for you if MSYS2 is on the *system* PATH, which
   it is on this machine. The same hazard has already produced two other
   failures: vcpkg used MSYS2's CMake to build MSVC targets (`RC1107` from the
   resource compiler), and would have used its ccache.
2. **Turn those five curl dependencies off in the preset**, so the question is
   never asked. KaiwaLens uses curl to download dictionaries over HTTPS; none
   of the five is needed for that.

Note what this means: **curl has a smaller feature set under MSVC than under
GCC**, where MSYS2 supplies all five. That is a real difference between the
two builds, not a temporary hack, and it should stay written down here.

`CMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON` looks like the tidier fix and is
not: curl calls `pkg_check_modules` after `find_package(PkgConfig)` without
re-checking, so disabling the package errors inside `FindPkgConfig.cmake`
rather than falling back.

Widen it as each piece starts building, in this order: `KAIWA_CORE`, then
`KAIWA_CLI`, then `KaiwaCPP_tests`, then the shells.

## What had to change, and why

### Embedded assets (`INCBIN`)

`incbin.h` embeds a file with a `.incbin` assembler directive inside an
`__asm__` block. MSVC has no x64 inline assembler, and incbin.h knows it:
under `_MSC_VER` its `INCBIN(...)` expands to a **declaration only**
(`incbin.h:357`) and expects another translation unit to define the symbols.
Nothing produced one, so every embedded asset was an undefined symbol at link
— 36 call sites across 7 files, 34 assets.

`tools/gen_embedded.py` now writes that translation unit: it scans the same
sources, reads the same files, and emits C definitions with incbin's layout.
`cmake/embedded_assets.cmake` wires it in **for MSVC only** — GCC and Clang
keep the inline-asm path, which costs no compile time. The trade-off is
stated plainly: the generated path is exercised only where it is used, so the
guard against it silently corrupting data is the existing suite (the Lua
modules must load; `basic_settings.yml` must parse).

The layout is not ours to choose. In particular `INCTXT` appends a NUL that is
**inside** `Size` — upstream: "the size of data included by this is one byte
larger than that of INCBIN". `YAML::Load(settings_BasicSettingsData)` needs
that terminator; `luaL_loadbuffer(..., lua_XSize)` must not be handed a byte
the compiler never wrote.

### Lua

The MSVC branch ran `msvcbuild.bat` in the extracted Lua tree. **The Lua 5.4.8
tarball does not contain that file** — it was dropped upstream — so configure
succeeded and the link then failed with no `lua54.lib`: dead code that looked
like support. The MinGW branch ran `make mingw`, which needs an MSYS2 `make`
on `PATH`.

`cmake/lua.cmake` now compiles Lua's ~32 C files as an ordinary CMake target
on every toolchain, plus the `luac` executable the bytecode step needs.
ExternalProject still fetches the tarball; only the build of it moved.

### Small portability items

- `KAIWA_PRETTY_FUNCTION` (`src/kaiwa_core/include/util/compiler.hpp`) —
  `__PRETTY_FUNCTION__` is GCC/Clang, `__FUNCSIG__` is its MSVC counterpart.
- `-DNOMINMAX` for all Windows builds. `windows.h` defines `min`/`max` as
  macros; the codebase writes `(std::max)(a, b)` in 103 places to dodge that,
  which is a workaround for a define we can simply set — and it only ever
  protected the files somebody remembered.

`localtime_r` needed nothing: all five sites already had `localtime_s` under
`#ifdef _WIN32`.

## What the second toolchain found

Recorded because the findings, not the build, are the return on this work.
Each was invisible under GCC.

| Finding | Where | Consequence |
|---|---|---|
| Export marker after the return type, 24 declarations | `settings/manager.hpp`, `user_notes.hpp` | `__declspec` must precede; MSVC calls it "redefinition; different linkage" |
| Declaration and definition disagreeing about `KAIWA_API`, 10 more | `unicode_convert.hpp`, `kaiwalens.hpp` | same |
| 22 functions re-declared by hand in an umbrella header | `kaiwalens.hpp` | the file already documented this defect class three times; two blocks survived the cleanup |
| Lua tarball downloaded with no `URL_HASH` | `CMakeLists.txt` | a 515-byte HTML error page was accepted as the tarball and failed later as "Unrecognized archive format" |
| `nlohmann-json` never found by CMake | `src/kaiwa_core` | compiled only because MSYS2's include path is implicit |
| `archive` / `bz2` linked by bare name | `src/kaiwa_core` | linked only because MSYS2's library path is implicit |
| UTF-8 source encoding never stated | all Japanese-bearing sources | `U'ぁ'` reported as "too many characters in constant" |
| `YAML_CPP_STATIC_DEFINE` set while yaml-cpp is built **shared** | `settings/manager.hpp`, `kaiwacli.cc` | **wrong on GCC too** — duplicated yaml-cpp's symbols into every consumer |
| `INCTXT` declares `unsigned char` under MSVC | vendored `incbin.h` | upstream bug; contradicts its own documentation |
| `std::any_of` without `<algorithm>` | `tst_kotoba_kanji_duel.cc` | transitive on libstdc++ only |
| Pointer into a destroyed temporary | `tst_constructions.cc`, 2 sites | **a real test bug.** GCC returned the freed bytes and the test passed |
| `std::chrono::current_zone()` | `kotoba_match_log.cc` | **would have reached users.** See below |

### The one that would have shipped

`MatchLog` timestamped its filename with `std::chrono::current_zone()`. MSVC's
standard library implements the time-zone database by loading `icu.dll`, which
Windows ships only from **10 1903 (build 18362)**. On 1809 — Enterprise LTSC
among them — the call throws

```
The specified module could not be found.
```

and takes the whole match log with it. libstdc++ carries its own database, so
the GCC build never noticed. An MSVC build would have failed on exactly the
long-term-support machines enterprises run, and on no developer's box.

It now uses the `localtime_s` / `localtime_r` pair the codebase already uses
for this in `kotoba_battle.cc`: no external database, same answer everywhere.

## Known-unresolved

- **MeCab** (`cmake/mecab.cmake`) has only a `if(NOT MSVC)` arm. Upstream
  supports MSVC; nobody has tried it here. The tokenizer falls back to
  max-match without it, so the preset turns it off.
- **`LINKER_LANGUAGE C`** is set on `KAIWA_CORE`
  (`src/kaiwa_core/CMakeLists.txt:295`), a C++ shared library. GCC tolerates
  it; MSVC may not.
- **The ImGui shells** are untried: `imgui`, `glfw` and `glad` all support
  MSVC, but `ocr_overlay_window.cc` and friends are a large Win32 surface
  written against MinGW's headers.
- **`onnxruntime`** already prefers the MSVC `.lib`
  (`cmake/onnxruntime.cmake:105`), so OCR may be *easier* under MSVC than
  MinGW — where it needs `dlltool` to synthesise an import library.
