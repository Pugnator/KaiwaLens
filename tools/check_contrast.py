#!/usr/bin/env python3
"""Measure text contrast in both KaiwaLens themes against UI-COLOR-001.

UI-COLOR-001 (Tier 1, platform requirement) requires a contrast ratio of at
least 4.5:1 for text, in BOTH themes. `docs/ui/UI_PROFILE.md` recorded NC-5:
"Text contrast has never been measured in either theme." This measures it.

The palettes are parsed out of src/kaiwa_app/kaiwa_theme.cc rather than
copied here, so this cannot drift from what the application paints. Add a
colour to the palette and this script sees it on the next run.

Ratios follow WCAG 2.x: relative luminance from linearised sRGB channels,
(L_lighter + 0.05) / (L_darker + 0.05).

Exit status is 1 if any pair that carries text falls below the floor, so this
can be used as a gate. Run: python tools/check_contrast.py
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

THEME_FILE = Path(__file__).resolve().parent.parent / "src" / "kaiwa_app" / "kaiwa_theme.cc"

# Text floor from UI-COLOR-001. The 3:1 figure is the large-text/non-text
# allowance in the same source; it is reported for context but only the 4.5
# floor is enforced, because these roles carry body text.
TEXT_FLOOR = 4.5
LARGE_TEXT_FLOOR = 3.0


def parse_palettes(text: str) -> dict[str, dict[str, int]]:
    """Pull `const KaiwaPalette kX = { /* role */ rgb(0xHHHHHH), ... };` blocks."""
    palettes: dict[str, dict[str, int]] = {}
    for match in re.finditer(
        r"const\s+KaiwaPalette\s+(\w+)\s*=\s*\{(.*?)\};", text, re.DOTALL
    ):
        name, body = match.group(1), match.group(2)
        roles = {
            role: int(value, 16)
            for role, value in re.findall(r"/\*\s*(\w+)\s*\*/\s*rgb\(0x([0-9A-Fa-f]{6})\)", body)
        }
        if roles:
            palettes[name] = roles
    return palettes


def luminance(hex_rgb: int) -> float:
    channels = [(hex_rgb >> 16) & 0xFF, (hex_rgb >> 8) & 0xFF, hex_rgb & 0xFF]
    linear = []
    for raw in channels:
        c = raw / 255.0
        linear.append(c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4)
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2]


def ratio(fg: int, bg: int) -> float:
    a, b = luminance(fg), luminance(bg)
    lighter, darker = max(a, b), min(a, b)
    return (lighter + 0.05) / (darker + 0.05)


# Every pair in which one role paints text on top of another. Derived from
# how the roles are documented in kaiwa_theme.hpp: ink/inkSoft are text,
# ground/surface/surfaceAlt are the things text sits on, accentInk is text on
# accent, and success/warning/danger are status text drawn on ground and
# surface.
def pairs(roles: dict[str, int]) -> list[tuple[str, str, str]]:
    grounds = ["ground", "surface", "surfaceAlt"]
    out: list[tuple[str, str, str]] = []
    for text_role in ("ink", "inkSoft"):
        for bg in grounds:
            out.append((text_role, bg, "body text"))
    for status in ("success", "warning", "danger"):
        for bg in ("ground", "surface"):
            out.append((status, bg, "status text"))
    out.append(("accentInk", "accent", "label on the primary action"))
    out.append(("accentInk", "accentHover", "label on the primary action, hovered"))
    # Gold used AS text. `accentText`, not `accent`: the fill gold does not
    # clear the floor on paper, which is why the two roles are separate.
    for bg in grounds:
        out.append(("accentText", bg, "gold emphasis text"))
    # Spec 022: the reading strip paints every word in one of these three.
    # They are body text on the strip's own ground, so they answer to the
    # same 4.5:1 floor as any other text role.
    for word in ("wordNew", "wordLearning", "wordKnown"):
        for bg in grounds:
            out.append((word, bg, "word familiarity"))
    # The card colours the words of an example sentence in these, on its
    # own surface: text roles like any other.
    for i in range(5):
        for bg in grounds:
            out.append((f"exampleWord{i}", bg, "example sentence word"))
    # Spec 025: the capture popups paint on their own ground.
    out.append(("popupInk", "popupGround", "popup text"))
    for i in range(5):
        out.append((f"popupWord{i}", "popupGround", "popup word"))
    return [(f, b, w) for f, b, w in out if f in roles and b in roles]


def main() -> int:
    if not THEME_FILE.exists():
        print(f"theme file not found: {THEME_FILE}", file=sys.stderr)
        return 2

    palettes = parse_palettes(THEME_FILE.read_text(encoding="utf-8"))
    if not palettes:
        print("no KaiwaPalette definitions found — has the file been restructured?", file=sys.stderr)
        return 2

    failures = 0
    for name, roles in sorted(palettes.items()):
        print(f"\n=== {name} ({len(roles)} roles) ===")
        print(f"{'text':<12} {'on':<12} {'ratio':>7}  {'':<4} use")
        for fg, bg, use in pairs(roles):
            r = ratio(roles[fg], roles[bg])
            if r >= TEXT_FLOOR:
                mark = "PASS"
            elif r >= LARGE_TEXT_FLOOR:
                mark = "LARGE"  # passes only if this text is never body size
                failures += 1
            else:
                mark = "FAIL"
                failures += 1
            print(f"{fg:<12} {bg:<12} {r:>6.2f}:1  {mark:<5} {use}")

    print(
        f"\nFloor {TEXT_FLOOR}:1 (UI-COLOR-001). "
        f"{failures} pair(s) below it."
    )
    if failures:
        print(
            "LARGE = between 3:1 and 4.5:1: acceptable only where the text is\n"
            "large (>=18.66px regular or >=14px bold) and never body copy."
        )
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
