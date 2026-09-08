# Building with MSVC

Status: **in progress (#381).** The shipping toolchain is MSYS2 UCRT64 GCC and
nothing here changes that. This document records how to try the MSVC path,
what already works, and what does not — so the next attempt starts from
evidence rather than from "it failed miserably" last time.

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
