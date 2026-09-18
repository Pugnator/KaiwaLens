#!/usr/bin/env python3
"""Every kaiwa_app window that calls ImGui::Begin must open its own frame.

This shell does not open one frame per loop iteration. Each draw*Window
function calls ImGui_ImplOpenGL3_NewFrame / ImGui_ImplGlfw_NewFrame /
ImGui::NewFrame itself and calls ImGui::Render at the end. A function that
calls ImGui::Begin without doing that dereferences a window that was never
begun — an access violation, not an assertion, so a release build simply
closes.

That is not hypothetical. drawKaiwa_appUpdatePrompt did exactly this from
the day it was written and nobody could see it, because the update check
pointed at a URL that 404'd and none of its three messages was reachable.
The moment the URL was fixed, checking for updates closed the application.

This is a LINT, not a behavioural test, and it is here because the real test
cannot run: imgui_test_engine needs an OpenGL 3.3 context and CI runners
have none. It catches the specific mistake that shipped; it does not prove
any window actually draws.

The honest fix is structural — let the render loop own one frame and reduce
the windows to drawing — at which point this check should be replaced by the
inverse one. See docs/ui/UI_PROFILE.md.

Usage:  python tools/check_imgui_frames.py [src/kaiwa_app]
Exit 1 if any file calls Begin without opening a frame.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

DEFAULT_DIR = Path("src/kaiwa_app")

# Files that legitimately draw inside a frame someone else opened. Each needs
# a reason, because an entry here is a promise that some caller owns the
# frame — the exact assumption that failed before.
EXEMPT: dict[str, str] = {
    # none today; every window in this shell opens its own frame.
}

BEGIN = re.compile(r"\bImGui::Begin(?:Child)?\s*\(")
NEWFRAME = re.compile(r"\bImGui::NewFrame\s*\(\s*\)")
RENDER = re.compile(r"\bImGui::Render\s*\(\s*\)")
BACKEND_NEWFRAME = re.compile(r"\bImGui_Impl(?:OpenGL3|Glfw)_NewFrame\s*\(\s*\)")


def strip_comments(text: str) -> str:
    """So a Begin( inside a comment does not count as a call."""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def main() -> int:
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_DIR
    if not root.is_dir():
        print(f"no such directory: {root}", file=sys.stderr)
        return 2

    problems: list[str] = []
    checked = 0

    for path in sorted(root.glob("*.cc")):
        source = strip_comments(path.read_text(encoding="utf-8", errors="replace"))

        # Begin, not BeginChild: a child is drawn inside a parent window and
        # says nothing about who owns the frame.
        top_level_begin = len(re.findall(r"\bImGui::Begin\s*\(", source))
        if top_level_begin == 0:
            continue

        checked += 1
        if path.name in EXEMPT:
            continue

        has_frame = bool(NEWFRAME.search(source))
        has_render = bool(RENDER.search(source))
        has_backend = bool(BACKEND_NEWFRAME.search(source))

        if not has_frame:
            problems.append(
                f"{path}: calls ImGui::Begin {top_level_begin}x but never ImGui::NewFrame.\n"
                f"    Begin outside a frame is an access violation. Either open a frame here\n"
                f"    (see dictionary_window.cc for the pattern) or add an EXEMPT entry saying\n"
                f"    which caller owns the frame."
            )
        elif not has_render:
            problems.append(
                f"{path}: opens a frame with ImGui::NewFrame but never calls ImGui::Render.\n"
                f"    A frame opened and never rendered strands ImGui mid-frame; the next\n"
                f"    NewFrame asserts, or in release walks a half-built draw list."
            )
        elif not has_backend:
            problems.append(
                f"{path}: calls ImGui::NewFrame without the backend NewFrame calls.\n"
                f"    ImGui_ImplOpenGL3_NewFrame and ImGui_ImplGlfw_NewFrame must precede it,\n"
                f"    or DisplaySize and input are whatever the previous frame left behind."
            )

    print(f"Checked {checked} window source(s) in {root}")
    if not problems:
        print("Every window that calls ImGui::Begin opens and closes its own frame.")
        return 0

    print(f"\n{len(problems)} problem(s):\n")
    for p in problems:
        print(f"  {p}\n")
    return 1


if __name__ == "__main__":
    sys.exit(main())
