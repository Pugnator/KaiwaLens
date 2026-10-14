#!/usr/bin/env python3
"""The platform boundary's guard (spec 026, FR-017, research R17).

After the Linux port, the only code in the tree that may speak to an
operating system is src/kaiwa_platform/win32/, linux/, macos/ and posix/
(what Linux and macOS share; spec 028 T012).
This finds everything else that does, and every include or CMakeLists.txt
whose name only matches the file on disk when case is ignored - Windows
forgives that and Linux does not, so it would reach Linux only as a build
failure (src/kaiwa_app/CmakeLists.txt and a dozen `<glfw/...>` includes did).

    python tools/check_platform_boundary.py            # report: counts per file, exit 0
    python tools/check_platform_boundary.py --enforce  # exit 1 on any finding
    python tools/check_platform_boundary.py --self-test

Scanned: src/, except the boundary itself, vendored code, and the
directories whose OS branches are already complete and out of the port's
scope (kaiwa_core: small _WIN32/POSIX pairs that must also build for
Android; kaiwa_cli: its console handler). Case is checked
everywhere under src/ and tests/.

Identifiers are matched in code only: comments and string literals are
blanked first, so a comment naming RegisterHotKey is not a finding.
"""
from __future__ import annotations

import argparse
import os
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FIXTURES = ROOT / "tests" / "data" / "platform_boundary"

# .mm and .m: macOS's Objective-C++ and Objective-C (spec 028).
SOURCE_EXT = {".cc", ".cpp", ".c", ".hpp", ".h", ".hh", ".inc", ".mm", ".m"}

# Directories whose OS code is allowed or not ours to police.
ALLOWED = [
    "src/kaiwa_platform/win32",
    "src/kaiwa_platform/linux",
    "src/kaiwa_platform/macos",
    "src/kaiwa_platform/posix",
    "src/kaiwa_core",
    "src/kaiwa_cli",
    "src/kaiwa_asr", # a standalone program like kaiwa_cli: binary stdio on Windows (spec 065)
]
VENDORED = [
    "src/kaiwa_app/imgui",
    "src/kaiwa_app/imgui_test_engine",
    "src/kaiwa_app/glfw",
    "src/kaiwa_app/glad",
    "src/kaiwa_app/readerwriterqueue",
    "src/kaiwa_cli/CLI11",
    "src/kaiwa_core/lua/luaunit",
    "tests/data/platform_boundary",  # the self-test's planted findings
    "tests/googletest",
]

# Headers that are an operating system's, not the language's or a
# portable library's. Matched case-insensitively on the include's path.
OS_HEADERS = re.compile(
    r"""^(?:
        windows\.h | winuser\.h | winbase\.h | windef\.h | winnt\.h | wingdi\.h |
        shellapi\.h | shlobj\.h | shlwapi\.h | shellscalingapi\.h | commctrl\.h | richedit\.h |
        objbase\.h | combaseapi\.h | sapi\.h | sphelper\.h | dwmapi\.h | wtsapi32\.h | gdiplus\.h |
        winsock2?\.h | ws2tcpip\.h | psapi\.h | tlhelp32\.h | processthreadsapi\.h | synchapi\.h |
        wincrypt\.h | winhttp\.h | wininet\.h | mmsystem\.h | knownfolders\.h | io\.h | direct\.h |
        x11/.* | xcb/.* | dbus/.* | pipewire/.* | spa/.* | wayland-.* | libspeechd\.h | speech-dispatcher/.* |
        sys/socket\.h | sys/un\.h | sys/file\.h | sys/mman\.h | sys/ipc\.h | sys/shm\.h | dlfcn\.h |
        glfw/glfw3native\.h |
        cocoa/.* | appkit/.* | foundation/.* | carbon/.* | coregraphics/.* | corefoundation/.* |
        screencapturekit/.* | avfoundation/.* | usernotifications/.* | applicationservices/.* |
        objc/.* | mach-o/dyld\.h
    )$""",
    re.IGNORECASE | re.VERBOSE,
)

# Operating-system identifiers, matched as whole words in code.
OS_IDENTIFIERS = """
HWND HDC HICON HBITMAP HMONITOR HINSTANCE HMODULE HMENU HBRUSH HFONT HRGN HGDIOBJ HGLOBAL HKEY
WPARAM LPARAM LRESULT UINT_PTR DWORD WORD BYTE BOOL LPCSTR LPCWSTR LPSTR LPWSTR MSG POINT RECT
SYSTEMTIME CLSID NOTIFYICONDATAW NOTIFYICONDATA BITMAPINFOHEADER BITMAPFILEHEADER BITMAPINFO
CALLBACK WINAPI APIENTRY
RegisterHotKey UnregisterHotKey PeekMessage PeekMessageW GetMessage GetMessageW TranslateMessage
DispatchMessage DispatchMessageW PostThreadMessage PostThreadMessageW PostMessage PostMessageW
SendMessage SendMessageW SendMessageA PostQuitMessage MsgWaitForMultipleObjects GetCurrentThreadId
RegisterClass RegisterClassEx RegisterClassExW CreateWindowEx CreateWindowExW DefWindowProc
DefWindowProcW DestroyWindow ShowWindow SetWindowPos SetWindowLongPtr SetWindowLongPtrW
GetWindowLongPtr GetWindowLongPtrW SetLayeredWindowAttributes SetWindowSubclass DefSubclassProc
RemoveWindowSubclass GetWindowRect ClientToScreen IsWindowVisible IsIconic FindWindow FindWindowW
GetForegroundWindow SetForegroundWindow GetCursorPos GetAsyncKeyState MonitorFromPoint
MonitorFromRect MonitorFromWindow GetMonitorInfo GetMonitorInfoW GetDpiForMonitor GetDpiForWindow
Shell_NotifyIcon Shell_NotifyIconW CreatePopupMenu InsertMenuW AppendMenuW TrackPopupMenu DestroyMenu
LoadIcon LoadIconW LoadImage LoadImageA LoadImageW SetClassLongPtr SetClassLongPtrA
GetDC ReleaseDC CreateCompatibleDC CreateCompatibleBitmap BitBlt GetDIBits DeleteObject DeleteDC
SelectObject BeginPaint EndPaint CreateFontW DrawTextW CreateRectRgn CreateRoundRectRgn CombineRgn
SetWindowRgn InvalidateRect
AddClipboardFormatListener RemoveClipboardFormatListener OpenClipboard CloseClipboard GetClipboardData
GlobalLock GlobalUnlock WTSRegisterSessionNotification WTSUnRegisterSessionNotification
CreateMutexA CreateMutexW ReleaseMutex CloseHandle GetLastError CreateProcessA CreateProcessW
ShellExecuteA ShellExecuteW GetModuleFileNameA GetModuleFileNameW GetModuleHandleA GetModuleHandleW
ExitProcess MessageBoxA MessageBoxW MessageBox
MultiByteToWideChar WideCharToMultiByte GetUserPreferredUILanguages GetLocaleInfoEx GetLocaleInfoW
GetNumberFormatEx GetDateFormatEx GetTimeFormatEx localtime_s gmtime_s fopen_s
CoInitializeEx CoUninitialize CoCreateInstance CoTaskMemFree CreateStreamOnHGlobal
glfwGetWin32Window glfwGetX11Display glfwGetX11Window glfwGetWaylandDisplay glfwGetWaylandWindow
XOpenDisplay XCloseDisplay XGrabKey XUngrabKey XQueryPointer XShapeCombineRectangles
XShmGetImage XGetImage XFixesSelectSelectionInput XChangeProperty XInternAtom XSendEvent
dbus_connection_open dbus_bus_get dbus_message_new_method_call pw_init pw_stream_new
spd_open spd_say dlopen dlsym flock
NSWindow NSApp NSApplication NSStatusItem NSMenu NSAlert NSPasteboard NSEvent NSScreen NSString
CGDisplayCreateImage CGMainDisplayID CGPreflightScreenCaptureAccess CGRequestScreenCaptureAccess
RegisterEventHotKey UnregisterEventHotKey SCScreenshotManager AVSpeechSynthesizer
glfwGetCocoaWindow glfwGetCocoaMonitor _NSGetExecutablePath
""".split()
IDENT_RE = re.compile(r"\b(" + "|".join(sorted(set(OS_IDENTIFIERS), key=len, reverse=True)) + r")\b")
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.MULTILINE)
DEFINE_NATIVE_RE = re.compile(r"^\s*#\s*define\s+GLFW_EXPOSE_NATIVE_\w+", re.MULTILINE)


def rel(p: Path, base: Path) -> str:
    return p.relative_to(base).as_posix()


def under(path: str, prefixes: list[str]) -> bool:
    return any(path == p or path.startswith(p + "/") for p in prefixes)


def blank_comments_and_strings(text: str) -> str:
    """Replace comments and string/char literals with spaces, keeping newlines
    so line numbers survive. Preprocessor include lines are kept whole."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif c == 'R' and text.startswith('R"', i):
            m = re.match(r'R"([^(\s]*)\(', text[i:])
            if m:
                end = text.find(")" + m.group(1) + '"', i)
                end = n if end < 0 else end + len(m.group(1)) + 2
                out.append(re.sub(r"[^\n]", " ", text[i:end]))
                i = end
            else:
                out.append(c)
                i += 1
        elif c in "\"'":
            # An include's path is not a string for our purposes.
            line_start = text.rfind("\n", 0, i) + 1
            if re.match(r"\s*#\s*include", text[line_start:i]):
                out.append(c)
                i += 1
                continue
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            out.append(c + " " * (j - i - 2) + (c if j - i >= 2 else ""))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


class HeaderIndex:
    """Every header under the scanned roots, by lowercased path suffix."""

    def __init__(self, roots: list[Path]):
        self.by_name: dict[str, list[str]] = defaultdict(list)
        for root in roots:
            if not root.exists():
                continue
            for dirpath, dirnames, filenames in os.walk(root):
                dirnames[:] = [d for d in dirnames if not d.startswith(".") and d not in ("build", "build-linux")]
                for f in filenames:
                    if Path(f).suffix.lower() in SOURCE_EXT or "." not in f:
                        full = Path(dirpath, f).as_posix()
                        self.by_name[f.lower()].append(full)

    def check(self, include: str) -> str | None:
        """None if an exact-case match exists or nothing matches (a system
        header); otherwise the on-disk spelling that only matches without case."""
        leaf = include.rsplit("/", 1)[-1].lower()
        candidates = self.by_name.get(leaf)
        if not candidates:
            return None
        want = "/" + include
        exact = [c for c in candidates if c.endswith(want)]
        if exact:
            return None
        loose = [c for c in candidates if c.lower().endswith(want.lower())]
        return loose[0] if loose else None


def scan(base: Path) -> dict[str, list[tuple[int, str]]]:
    findings: dict[str, list[tuple[int, str]]] = defaultdict(list)
    src = base / "src"
    tests = base / "tests"
    index = HeaderIndex([src, tests, base / "externals"])

    # CMakeLists.txt spelled another way: CMake on Linux looks for the exact name.
    for root in (src, tests, base):
        if not root.exists():
            continue
        walk = os.walk(root) if root != base else [(str(base), [], os.listdir(base))]
        for dirpath, dirnames, filenames in walk:
            dirnames[:] = [d for d in dirnames if not d.startswith(".") and d not in ("build", "build-linux")]
            for f in filenames:
                if f.lower() == "cmakelists.txt" and f != "CMakeLists.txt":
                    path = rel(Path(dirpath, f), base)
                    if not under(path, VENDORED):
                        findings[path].append((0, f"named '{f}': CMake on Linux looks for 'CMakeLists.txt'"))

    for root in (src, tests):
        if not root.exists():
            continue
        for p in sorted(root.rglob("*")):
            if not p.is_file() or p.suffix.lower() not in SOURCE_EXT:
                continue
            path = rel(p, base)
            if under(path, VENDORED) or "/build/" in path:
                continue
            text = p.read_text(encoding="utf-8", errors="replace")
            police = path.startswith("src/") and not under(path, ALLOWED)
            for m in INCLUDE_RE.finditer(text):
                line = text.count("\n", 0, m.start()) + 1
                inc = m.group(2).strip()
                if police and OS_HEADERS.match(inc):
                    findings[path].append((line, f"includes OS header <{inc}>"))
                on_disk = index.check(inc)
                if on_disk:
                    findings[path].append((line, f"include '{inc}' matches '{on_disk}' only if case is ignored"))
            if not police:
                continue
            code = blank_comments_and_strings(text)
            for m in DEFINE_NATIVE_RE.finditer(code):
                findings[path].append((code.count("\n", 0, m.start()) + 1, "exposes native GLFW handles"))
            for m in IDENT_RE.finditer(code):
                line_start = code.rfind("\n", 0, m.start()) + 1
                if re.match(r"\s*#\s*include", code[line_start:m.start()]):
                    continue
                # ImGui::GetCursorPos, image.pixels: a name another library
                # or object owns. A bare call, or ::GetCursorPos, is the OS's.
                before = code[max(0, m.start() - 64):m.start()]
                if re.search(r"(\w\s*::|\.|->)\s*$", before):
                    continue
                findings[path].append((code.count("\n", 0, m.start()) + 1, f"uses {m.group(1)}"))
    return findings


def report(findings: dict[str, list[tuple[int, str]]], verbose: bool) -> int:
    files = sorted(findings)
    total = sum(len(v) for v in findings.values())
    for f in files:
        items = findings[f]
        kinds = sorted({msg.split(" ", 1)[0] if msg.startswith("uses") else msg for _, msg in items})
        print(f"{f}: {len(items)}")
        if verbose:
            for line, msg in items:
                print(f"    {line}: {msg}")
        else:
            sample = sorted({m for _, m in items})[:4]
            for m in sample:
                print(f"    {m}")
    print(f"check_platform_boundary: {len(files)} file(s), {total} finding(s) outside the platform boundary")
    return len(files)


def self_test() -> int:
    """The fixtures hold one planted finding of each kind and one clean file;
    a guard that has quietly stopped finding things fails here."""
    findings = scan(FIXTURES)
    expect = {
        "src/app/uses_windows.cc": ["includes OS header <windows.h>", "uses HWND", "uses RegisterHotKey",
                                    "uses DeleteObject"],
        "src/app/uses_x11.cc": ["includes OS header <X11/Xlib.h>", "uses XGrabKey"],
        "src/app/native_glfw.cc": ["exposes native GLFW handles", "includes OS header <GLFW/glfw3native.h>"],
        "src/app/wrong_case.cc": ["include 'Lib/Header.hpp' matches"],
        "src/app/Cmakelists.txt": ["named 'Cmakelists.txt'"],
        "src/app/uses_cocoa.mm": ["includes OS header <Cocoa/Cocoa.h>", "uses NSWindow", "uses glfwGetCocoaWindow"],
    }
    ok = True
    for path, needles in expect.items():
        got = [m for _, m in findings.get(path, [])]
        for needle in needles:
            if not any(g.startswith(needle) for g in got):
                print(f"self-test: {path} should report '{needle}', got {got}")
                ok = False
    for clean in ("src/app/clean.cc", "src/kaiwa_platform/win32/allowed.cc", "src/kaiwa_platform/macos/allowed.mm",
                  "src/app/comments_only.cc"):
        if findings.get(clean):
            print(f"self-test: {clean} should be clean, got {findings[clean]}")
            ok = False
    print("check_platform_boundary self-test:", "ok" if ok else "FAILED")
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--enforce", action="store_true", help="exit 1 on any finding")
    ap.add_argument("--self-test", action="store_true", help="run against tests/data/platform_boundary")
    ap.add_argument("-v", "--verbose", action="store_true", help="every finding with its line")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    files = report(scan(ROOT), args.verbose)
    if args.enforce and files:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
