# Building with MSVC

MSVC is the default Windows toolchain, for developer builds and releases
([windows_build_decisions.md](windows_build_decisions.md), 004):
`tools/win_build.bat`, `tools/build_installers.cmd` and `tools/release_upload.cmd` all build
`build`, and enter the developer environment themselves.

The `msvc-full` preset builds the complete KaiwaLens Windows app with required
PaddleOCR, the CLI and Windows packaging targets. The older `msvc` preset
remains available for an engine-only build. Full-build verification is tracked
in [spec 063](../specs/063-full-msvc-build/tasks.md).

Verified on 2026-10-12 with MSVC 14.38 x64: full app, CLI, OCR and both
packaging targets. C++ verification passed 968 cases with 14 documented skips;
47 OCR unit cases, 30 inference smoke cases and the corpus-backed OCR hotkey
case passed. Eight settings, grammar and release-note UI cases passed, as did
19 dictionary-free Lua suites. Package installation and Store certification
remain separate checks.

Install Visual Studio 2022 with Desktop development with C++, a Windows SDK,
CMake 3.21+, Ninja and Python 3.8+. Bootstrap vcpkg and set `VCPKG_ROOT` to its
checkout. The manifest supplies OpenSSL, libarchive, bzip2, nlohmann-json and
zlib; other dependencies come from repository sources or verified downloads.
The current OCR engine uses ONNX Runtime and does not require OpenCV or MeCab.

From PowerShell:

```powershell
$env:VCPKG_ROOT = 'C:/vcpkg'
& tools/msvc_build.ps1 -Configure
```

The wrapper locates Visual Studio, enters its x64 developer environment,
removes MSYS2 runtime directories from PATH and builds into `build`.
The first dependency build can take considerably longer than an app rebuild.
It keeps dependency downloads and the binary cache inside that build directory.
The manifest pins vcpkg baseline
`e456309491fd875487bf02b8a0dca76c1b1b00cc`; that commit must be available in your
vcpkg checkout. Fetch it if using an older shallow checkout.

Alternatively, from an x64 Developer PowerShell:

```powershell
cmake --preset msvc-full
cmake --build --preset msvc-full --parallel 8
cmake --build build --target BuildInstaller
cmake --build build --target BuildMSIX
```

Only the configure needs the developer environment. It records the
environment's `INCLUDE` and `LIB` in the cache, so a later
`cmake --build build` works from an ordinary PowerShell as well.

Inno Setup is required for `BuildInstaller`; the Windows SDK provides MakeAppx
for `BuildMSIX`. Both package the selected build directory. Installer and MSIX
candidates appear under `build/bin`, separate from the GCC release
artifacts. MSIX identity, signing and Store submission are described in
[MSIX.md](MSIX.md).

App fonts, release notes, tour artwork and translated strings use generated C
arrays under MSVC. Their definitions are generated together for each executable
rather than relying on assembler directives supported by GCC.

Run the DLL audit inside the developer environment before packaging:

```powershell
python tools/check_shipped_dlls.py build
```

It uses dumpbin when objdump is absent. Dependencies must resolve from the
payload or Windows itself; a globally installed Visual C++ runtime cannot hide
a missing packaged DLL.

Store publication does not require MSVC. Microsoft supports both MSIX and
existing EXE/MSI distribution, subject to their respective packaging, signing
and certification requirements: [Microsoft guidance](https://learn.microsoft.com/en-us/windows/apps/distribute-through-store/how-to-distribute-your-win32-app-through-microsoft-store).
