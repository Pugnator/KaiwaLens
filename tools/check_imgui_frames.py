#!/usr/bin/env python3
"""The render loop owns the ImGui frame. Windows only draw.

Each draw*Window used to open and close its own frame: three backend calls
in, three out, in every one of nine files. A window that forgot did not
assert — it dereferenced a window that was never begun, and the application
closed with no message. drawKaiwa_appUpdatePrompt forgot from the day it was
written, invisibly, because the update check pointed at a URL that 404'd and
none of its messages could be reached. The day the URL was fixed, checking
for updates closed the app.

That is now structural rather than a thing to remember. `main()` opens one
frame per iteration and closes it before the swap; the windows draw into it.
kotoba_app and the UI-test host do the same. It is also what makes the
windows testable at all — imgui_test_engine drives a host loop shaped
exactly like this one, which is how kotoba_ui_tests works.

This check enforces the arrangement in both directions:

  * a window source must NOT open a frame — that is the loop's job, and two
    frames in one iteration is the mirror-image crash;
  * a host must open AND close one — a frame opened and never rendered
    strands ImGui mid-frame, and the next NewFrame walks a half-built draw
    list.

Usage:  python tools/check_imgui_frames.py
Exit 1 on violation.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

# Loops that legitimately own a frame. Everything else that draws must not.
HOSTS = {
    Path("src/kaiwa_app/main.cc"),
    Path("src/kotoba_app/main.cc"),
    Path("src/kotoba_app/ui_tests_main.cc"),
    Path("src/kaiwa_app/ui_tests/ui_tests_main.cc"),
}

# Each folder is read on its own (no recursion): ui_tests is listed because
# KaiwaLens's test host lives there (spec 029).
WINDOW_DIRS = [Path("src/kaiwa_app"), Path("src/kaiwa_app/ui_tests"), Path("src/kotoba_app")]

NEWFRAME = re.compile(r"\bImGui::NewFrame\s*\(\s*\)")
RENDER = re.compile(r"\bImGui::Render\s*\(\s*\)")
BACKEND_GL = re.compile(r"\bImGui_ImplOpenGL3_NewFrame\s*\(\s*\)")
BACKEND_GLFW = re.compile(r"\bImGui_ImplGlfw_NewFrame\s*\(\s*\)")
DRAWDATA = re.compile(r"\bImGui_ImplOpenGL3_RenderDrawData\s*\(")
BEGIN = re.compile(r"\bImGui::Begin\s*\(")


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def main() -> int:
    problems: list[str] = []
    windows = 0
    hosts_seen = 0

    for directory in WINDOW_DIRS:
        if not directory.is_dir():
            print(f"no such directory: {directory}", file=sys.stderr)
            return 2
        for path in sorted(directory.glob("*.cc")):
            source = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
            opens = bool(NEWFRAME.search(source))
            key = Path(*path.parts)  # normalise for comparison

            if key in HOSTS:
                hosts_seen += 1
                if not opens:
                    problems.append(
                        f"{path}: is a render host but never calls ImGui::NewFrame.\n"
                        f"    The windows it drives no longer open frames themselves."
                    )
                    continue
                missing = [
                    name
                    for name, rx in (
                        ("ImGui_ImplOpenGL3_NewFrame", BACKEND_GL),
                        ("ImGui_ImplGlfw_NewFrame", BACKEND_GLFW),
                        ("ImGui::Render", RENDER),
                        ("ImGui_ImplOpenGL3_RenderDrawData", DRAWDATA),
                    )
                    if not rx.search(source)
                ]
                if missing:
                    problems.append(
                        f"{path}: opens a frame but is missing {', '.join(missing)}.\n"
                        f"    A frame opened and never rendered strands ImGui mid-frame."
                    )
                continue

            if not BEGIN.search(source):
                continue
            windows += 1
            if opens:
                problems.append(
                    f"{path}: opens its own ImGui frame, but the render loop already did.\n"
                    f"    Two NewFrames in one iteration is the mirror image of the crash\n"
                    f"    this arrangement exists to prevent. Draw only; let the loop in\n"
                    f"    main() own the frame. If this file really is a host, add it to\n"
                    f"    HOSTS in this script and say which loop it runs."
                )

    print(f"Checked {windows} window source(s) and {hosts_seen} render host(s)")
    if not problems:
        print("The render loops own the frames; the windows only draw.")
        return 0

    print(f"\n{len(problems)} problem(s):\n")
    for p in problems:
        print(f"  {p}\n")
    return 1


if __name__ == "__main__":
    sys.exit(main())
