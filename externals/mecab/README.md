# MeCab 0.996 — vendored engine sources (issue #317)

The morphological-analysis engine from [taku910/mecab](https://github.com/taku910/mecab),
used under the **BSD-3-Clause arm** of its tri-licence (see `COPYING`, `BSD`).

## What is here, and what deliberately is not

`src/` contains the 22 library translation units from upstream's own Windows
library list (`Makefile.msvc.in`, `OBJ` + `libmecab.obj`) and all headers.
**Not** vendored: the CLI tools (`mecab.cpp`, `mecab-dict-index.cpp`,
`mecab-cost-train.cpp`, …) — we embed the library, we do not ship the tools —
and no dictionary. The dictionary is UniDic, which the updater already
downloads; MeCab is the engine only.

## Build

Compiled as a static library by `cmake/mecab.cmake`, only when
`KAIWA_WITH_MECAB=ON` (default OFF). The defines mirror upstream's Windows
build (`Makefile.msvc.in`): `MECAB_USE_THREAD`, `HAVE_GETENV`,
`HAVE_WINDOWS_H`, `DIC_VERSION=102`, `VERSION="0.996"`, `PACKAGE="mecab"`.
`HAVE_ICONV` is **not** defined: on Windows MeCab's `Iconv` falls back to
`MultiByteToWideChar`/`WideCharToMultiByte` (see `iconv_utils.cpp`), so there
is no libiconv dependency.

## Local modifications

Two, both keyed on `MECAB_STATIC` and marked in place:

* `src/mecab.h` — added a `MECAB_STATIC` branch to the Windows linkage macro.
  Upstream only offers `dllexport`/`dllimport`; a static archive linked into
  `kaiwa_core.dll` needs plain linkage, or the whole MeCab C API would be
  re-exported from our DLL (#300 made that export table deliberate).
* `src/libmecab.cpp` — under `MECAB_STATIC`, the Win32 `DllMain`/TLS error
  channel is bypassed in favour of the portable `__thread` buffer used on
  every other platform. The DllMain would otherwise collide with the host
  binary's own at link time — and never run even if renamed, leaving
  `getLastError()` permanently at "Unknown Error". `DllInstance` stays
  defined (utils.cpp references it; NULL means "resolve against the host
  executable", which is right for us).

Upstream is effectively frozen (last release 2013); do not expect to rebase.

## Known MinGW limitation

On MinGW, `WPATH()` in `common.h` passes *narrow* paths to `std::ifstream`
(only the mmap path goes through `CreateFileW`). Text resources of the
dictionary (`dicrc`) read through the ANSI code page, so a dictionary
directory containing non-ASCII characters may fail to load. The dictionary
lives under the KaiwaLens data directory; keep that path ASCII.
