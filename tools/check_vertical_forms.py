#!/usr/bin/env python3
"""Hold the vertical-form table against Unicode and the bundled font (spec 025, T009).

Reads src/kaiwa_app/jtext/vertical_forms.cc and checks, for every row:

- Substitute: the target is the codepoint Unicode itself names as the
  vertical form of the source (a <vertical> decomposition in the presentation
  form blocks), and the bundled font has a glyph for it.
- Rotate: Unicode names NO vertical form for the source - otherwise the row
  should substitute, not turn.
- Offset / Keep / any: the font has the source glyph.

Writes the report to tests/data/jtext/vertical-forms-check.txt when --write is
given, so the check's evidence is in the tree; exits 1 on any finding.
"""
from __future__ import annotations

import pathlib
import re
import sys
import unicodedata

ROOT = pathlib.Path(__file__).resolve().parent.parent
TABLE = ROOT / "src" / "kaiwa_app" / "jtext" / "vertical_forms.cc"
FONT = ROOT / "fonts" / "NotoSansJP-Regular.ttf"
REPORT = ROOT / "tests" / "data" / "jtext" / "vertical-forms-check.txt"

ROW = re.compile(r"\{0x([0-9A-Fa-f]{4,6}),\s*VerticalForm::(\w+),\s*(0x[0-9A-Fa-f]{4,6}|0)\}")


def unicode_vertical_forms() -> dict[int, int]:
    """source codepoint -> its vertical presentation form, from UnicodeData."""
    out: dict[int, int] = {}
    for cp in list(range(0xFE10, 0xFE1A)) + list(range(0xFE30, 0xFE50)):
        decomposition = unicodedata.decomposition(chr(cp))
        if decomposition.startswith("<vertical>"):
            source = int(decomposition.split()[1], 16)
            out.setdefault(source, cp)
    return out


def main() -> int:
    write = "--write" in sys.argv
    rows = [(int(a, 16), form, int(b, 16) if b != "0" else 0) for a, form, b in ROW.findall(TABLE.read_text(encoding="utf-8"))]
    if not rows:
        print("check_vertical_forms: no rows parsed from", TABLE)
        return 1
    try:
        from fontTools.ttLib import TTFont  # type: ignore
    except ImportError:
        print("check_vertical_forms: fontTools is not installed (pip install fonttools)")
        return 1
    cmap = TTFont(str(FONT)).getBestCmap()
    forms = unicode_vertical_forms()

    lines = [f"vertical forms: {len(rows)} rows in {TABLE.relative_to(ROOT)} against {FONT.name}", ""]
    findings = 0
    for cp, form, sub in rows:
        name = unicodedata.name(chr(cp), "?")
        status = "ok"
        if cp not in cmap:
            status = "MISSING source glyph"
        # Unicode names the vertical forms' sources by their ASCII base
        # (FE35 decomposes to U+0028, not to the full-width U+FF08 Japanese
        # text actually uses), so a full-width source is read through its
        # compatibility base.
        base = ord(unicodedata.normalize("NFKC", chr(cp))[0])
        expected = forms.get(cp, forms.get(base))
        if form == "Substitute":
            if expected != sub:
                status = f"WRONG target: Unicode says {expected:#06x}" if expected else "WRONG: Unicode has no vertical form, should Rotate"
            elif sub not in cmap:
                status = f"MISSING target glyph {sub:#06x}"
        elif form == "Rotate" and expected:
            status = f"WRONG: Unicode has a vertical form {expected:#06x}, should Substitute"
        findings += status != "ok"
        target = f" -> {sub:#06x}" if sub else ""
        lines.append(f"{cp:#06x} {chr(cp)} {form:<10}{target:<12} {status:<24} {name}")
    # Anything Unicode has a vertical form for and the table does not list.
    listed = {cp for cp, _, _ in rows}
    unlisted = sorted(cp for cp in forms if cp not in listed)
    lines.append("")
    lines.append(f"Unicode vertical forms not in the table ({len(unlisted)}): " +
                 " ".join(f"{cp:#06x}({chr(cp)})" for cp in unlisted))
    lines.append("")
    lines.append(f"{findings} finding(s)")
    report = "\n".join(lines) + "\n"
    print(report)
    if write:
        REPORT.parent.mkdir(parents=True, exist_ok=True)
        REPORT.write_text(report, encoding="utf-8", newline="\n")
        print("written", REPORT.relative_to(ROOT))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
