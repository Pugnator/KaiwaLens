#!/usr/bin/env python3
"""Verify every DLL the shipped binaries need is actually in build/bin.

Why this exists. The installers package `build\\bin\\*.dll`, and that
directory is filled from a HARDCODED list in the root CMakeLists.txt. A
developer machine has MSYS2's bin directory on PATH, so a dependency missing
from that list still resolves locally and the app starts — then fails on a
user's machine with "The code execution cannot proceed because X.dll was not
found". That is exactly how 0.40.24 shipped without libbrotlidec.dll, which
libcurl.dll imports.

So this walks the import graph of everything in build/bin transitively,
resolving each name against build/bin itself and a list of DLLs Windows
always provides, and reports anything left over. It deliberately does NOT
consult PATH — searching PATH is what hides the bug.

The other half: the glob packages whatever is in build/bin, so a DLL left
there by an older toolchain (25 MinGW DLLs rode along in 0.93.11 from the GCC
builds that once shared the folder) ships too, though nothing loads it. So it
also reports every DLL that neither the application nor the CLI reaches by
imports, apart from the ones ONNX Runtime loads by name (RUNTIME_LOADED).

Usage:  python tools/check_shipped_dlls.py [build_dir]
Exit 1 if anything is missing or left over, so it can gate a release.
"""

from __future__ import annotations

import re
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

# DLLs shipped by Windows itself. Anything matching these is fine to import
# without packaging it. The api-ms-win-* and ext-ms-* families are the UCRT
# and API-set stubs; the rest are core OS libraries this code touches.
# shcore is Windows 8.1's per-monitor DPI library (GetDpiForMonitor, used by
# the practice page); System32 has it on every Windows this app supports.
# d3d12 is Direct3D 12, which DirectML runs on: part of Windows 10 and 11.
SYSTEM_PATTERNS = [
    re.compile(r"^api-ms-win-", re.I),
    re.compile(r"^ext-ms-", re.I),
    re.compile(
        r"^(kernel32|user32|gdi32|gdiplus|advapi32|shell32|shlwapi|ole32|oleaut32|"
        r"comdlg32|comctl32|version|ws2_32|wsock32|winmm|winspool|imm32|"
        r"setupapi|cfgmgr32|crypt32|secur32|bcrypt|ncrypt|wintrust|"
        r"dwmapi|uxtheme|opengl32|glu32|dbghelp|psapi|userenv|netapi32|"
        r"iphlpapi|dnsapi|rpcrt4|msvcrt|ntdll|powrprof|propsys|"
        r"wtsapi32|sapi|msimg32|mpr|d3d9|d3d11|d3d12|dxgi|mf|mfplat|mfreadwrite|"
        r"mfuuid|avicap32|avifil32|msvfw32|oleacc|windowscodecs|urlmon|"
        r"wininet|winhttp|cryptui|authz|sspicli|combase|coredll|shcore|mmdevapi|audioses)\.dll$",
        re.I,
    ),
]


# DLLs the product loads by name at run time, which no import table shows:
# ONNX Runtime loads its DirectML provider's library and its shared providers
# bridge itself. Everything else in bin must be reachable by imports.
RUNTIME_LOADED = {"directml.dll", "onnxruntime_providers_shared.dll"}

# The Visual C++ runtime is deployed as a set, and the licence note names the set,
# so a member nothing imports directly (concrt140, msvcp140_2) is not left over.
VC_RUNTIME = re.compile(r"^(msvcp140|vcruntime140|concrt140)[\w]*\.dll$", re.I)


def is_system(name: str) -> bool:
    return any(p.search(name) for p in SYSTEM_PATTERNS)


def imports_of(path: Path) -> list[str]:
    """DLL names from a PE file; supports GCC and native MSVC environments."""
    if shutil.which("objdump"):
        out = subprocess.check_output(["objdump", "-p", str(path)], text=True, errors="replace")
        return re.findall(r"DLL Name:\s*(\S+)", out)
    if shutil.which("dumpbin"):
        out = subprocess.check_output(["dumpbin", "/nologo", "/dependents", str(path)], text=True, errors="replace")
        return re.findall(r"^\s+(\S+\.dll)\s*$", out, flags=re.I | re.M)
    raise RuntimeError("DLL verification requires objdump or MSVC dumpbin on PATH")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", nargs="?", default="build")
    parser.add_argument("--product-only", action="store_true", help="Check the app, CLI and packaged DLLs; exclude test and installer programs")
    args = parser.parse_args()
    build = Path(args.build_dir)
    bindir = build / "bin"
    if not bindir.is_dir():
        print(f"no such directory: {bindir}", file=sys.stderr)
        return 2

    present = {p.name.lower(): p for p in bindir.glob("*.dll")}
    roots = sorted(bindir.glob("*.exe")) + sorted(bindir.glob("*.dll"))
    # The speech helper has a folder of its own (bin/asr): its libraries beside
    # it, and the C++ runtime the installer copies in from bin.
    asrdir = bindir / "asr"
    asr_present = {}
    asr_roots = []
    if asrdir.is_dir() and not args.product_only:
        asr_present = {p.name.lower(): p for p in asrdir.glob("*.dll")}
        for low, path in present.items():
            if re.match(r"^(vcruntime|msvcp|concrt)", low):
                asr_present.setdefault(low, path)
        asr_roots = sorted(asrdir.glob("*.exe")) + sorted(asrdir.glob("*.dll"))
    if args.product_only:
        roots = [p for p in roots if p.suffix.lower() == ".dll" or p.name.lower() in ("kaiwa_app.exe", "kaiwa_cli.exe")]
    if not roots:
        print(f"nothing to check in {bindir}", file=sys.stderr)
        return 2

    seen: set[str] = set()
    missing: dict[str, set[str]] = {}

    def walk(start, available, label):
        queue = list(start)
        visited: set[str] = set()
        while queue:
            current = queue.pop()
            key = current.name.lower()
            if key in visited:
                continue
            visited.add(key)
            for dep in imports_of(current):
                low = dep.lower()
                if is_system(dep):
                    continue
                if low in available:
                    if low not in visited:
                        queue.append(available[low])
                else:
                    missing.setdefault(dep, set()).add(label + current.name)
        return visited

    seen = walk(roots, present, "")
    if asr_roots:
        asr_seen = walk(asr_roots, asr_present, "asr/")
        print(f"Checked {len(asr_seen)} binaries in {asrdir}")

    print(f"Checked {len(seen)} binaries in {bindir}")

    # What the product reaches: the application and the CLI, and what ONNX
    # Runtime loads by name. A DLL outside that set is packaged for nothing.
    product = [bindir / n for n in ("kaiwa_app.exe", "kaiwa_cli.exe") if (bindir / n).is_file()]
    orphans: list[Path] = []
    if product:
        reached = walk(product + [present[n] for n in sorted(RUNTIME_LOADED) if n in present], present, "")
        orphans = sorted(
            (p for low, p in present.items() if low not in reached and not VC_RUNTIME.match(low)),
            key=lambda p: p.name.lower(),
        )

    status = 0
    if missing:
        status = 1
        print(f"\nMISSING from {bindir} — these would ship broken:\n")
        for dep in sorted(missing):
            importers = ", ".join(sorted(missing[dep]))
            print(f"  {dep}\n      imported by: {importers}")
        print(
            "\nBundle these runtime dependencies in CMakeLists.txt or the toolchain packaging step. They resolve on a\n"
            "developer machine only because MSYS2's bin is on PATH; a user has no\n"
            "such directory and the application will not start."
        )
    if orphans:
        status = 1
        size = sum(p.stat().st_size for p in orphans) / 1048576
        print(f"\nLEFT OVER in {bindir} — nothing loads these, and the installer would package them ({size:.1f} MB):\n")
        for p in orphans:
            print(f"  {p.name}")
        print(
            "\nDelete them: they are what an older toolchain left in the folder. If the product does load one at\n"
            "run time by name, add it to RUNTIME_LOADED in this script."
        )
    if status == 0:
        print("All non-system imports are present, and nothing is left over. Safe to package.")
    return status


if __name__ == "__main__":
    sys.exit(main())
