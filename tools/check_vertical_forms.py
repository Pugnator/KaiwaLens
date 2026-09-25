#!/usr/bin/env python3
"""Hold the vertical-form table against Unicode and the bundled font (spec 025, T009).

Reads src/kaiwa_app/jtext/vertical_forms.cc and checks, for every row:

- Substitute: the target is the codepoint Unicode itself names as the
  vertical form of the source (a <vertical> decomposition in the presentation
  form blocks), and the bundled font has a glyph for it.
- Rotate: Unicode names NO vertical form for the source - otherwise the row
  should substitute, not turn.
- Offset / Keep / any: the font has the source glyph.

And kEmBoxTop in vertical_forms.hpp - where a column cell's em box starts
above the baseline - against the font's OS/2 typo ascender, with the em
box's bottom (typo descender) on the BASE table's ideographic baseline.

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
HEADER = ROOT / "src" / "kaiwa_app" / "jtext" / "vertical_forms.hpp"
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
    font = TTFont(str(FONT))
    cmap = font.getBestCmap()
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

    # The em box the widget places each column glyph by (spec 025 T034).
    match = re.search(r"kEmBoxTop\s*=\s*([0-9.]+)f", HEADER.read_text(encoding="utf-8"))
    upm = font["head"].unitsPerEm
    os2 = font["OS/2"]
    ideo = None
    if "BASE" in font and font["BASE"].table.HorizAxis is not None:
        axis = font["BASE"].table.HorizAxis
        tags = list(axis.BaseTagList.BaselineTag)
        for record in axis.BaseScriptList.BaseScriptRecord:
            if record.BaseScriptTag in ("hani", "kana") and record.BaseScript.BaseValues and "ideo" in tags:
                ideo = record.BaseScript.BaseValues.BaseCoord[tags.index("ideo")].Coordinate
    top = os2.sTypoAscender / upm
    em_status = "ok"
    if match is None:
        em_status = "MISSING kEmBoxTop in " + str(HEADER.relative_to(ROOT))
    elif abs(float(match.group(1)) - top) > 1e-6:
        em_status = f"WRONG: the font's typo ascender is {top:.3f} em"
    elif ideo is None or ideo != os2.sTypoDescender or os2.sTypoAscender - os2.sTypoDescender != upm:
        em_status = f"WRONG: the typo box {os2.sTypoDescender}..{os2.sTypoAscender} is not one em on the ideographic baseline ({ideo})"
    findings += em_status != "ok"
    lines.append("")
    lines.append(f"em box: kEmBoxTop {match.group(1) if match else '?'} against typo {os2.sTypoDescender}..{os2.sTypoAscender} "
                 f"of {upm}, BASE ideo {ideo}: {em_status}")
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
