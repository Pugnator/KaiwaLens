#!/usr/bin/env python3
"""fontTools' reading of the bundled font's vertical tables, for the C++ reader
to be held against (spec 025, research R12).

Writes tests/data/jtext/font-vertical-expect.txt:

  metrics <unitsPerEm> <hhea ascender> <hhea descender> <typo ascender> <typo descender> <glyphs>
  cmap <codepoint hex> <glyph>          - the reference strings' characters, a supplementary kanji, ASCII
  vert <source glyph> <final glyph>     - every `vert` substitution, its lookups applied in order
  locl <source glyph> <final glyph>     - every Japanese `locl` substitution, the same way
  vmtx <glyph> <advance> <top bearing>  - every glyph a vert/locl line names, and every cmap line's glyph
  hmtx <glyph> <advance>                - the same glyphs' horizontal advances

Features are chosen as a shaper chooses them for lang="ja": the kana script's
JAN language system.

tst_font_tables.cc (cpp_tests) reads the same font with JText::FontTables and
compares every line. And regenerates tests/data/jtext/judgement.txt: the
reference strings' characters whose column form differs from upright - the
font's vertical glyph, or turned by Unicode's orientation - keeping every
verdict already written.

    python tools/check_vertical_forms.py [--check]

--check exits 1 when either file would change.
"""
from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
FONT = ROOT / "fonts" / "NotoSansJP-Regular.ttf"
PAGE = ROOT / "tests" / "data" / "jtext" / "reference.html"
EXPECT = ROOT / "tests" / "data" / "jtext" / "font-vertical-expect.txt"
JUDGEMENT = ROOT / "tests" / "data" / "jtext" / "judgement.txt"
ORIENTATION = ROOT / "tools" / "data" / "VerticalOrientation.txt"

EXTRA = [0x41, 0x6F22, 0x20B9F, 0x3042]  # A, 漢, 𠮟 (beyond the BMP), あ


def orientation() -> dict[int, str]:
    out: dict[int, str] = {}
    for line in ORIENTATION.read_text(encoding="utf-8").splitlines():
        m = re.match(r"^([0-9A-F]{4,6})(?:\.\.([0-9A-F]{4,6}))?\s*;\s*(U|R|Tu|Tr)\b", line)
        if m:
            first = int(m.group(1), 16)
            last = int(m.group(2), 16) if m.group(2) else first
            for cp in range(first, last + 1):
                out[cp] = m.group(3)
    return out


def lookups_for(gsub, feature: str) -> list[int]:
    """The lookups `feature` runs for Japanese, as a shaper picks them: script
    kana (else hani, else DFLT), language JAN (else the default)."""
    records = {sr.ScriptTag: sr.Script for sr in gsub.ScriptList.ScriptRecord}
    for script in ("kana", "hani", "DFLT"):
        s = records.get(script)
        if s is None:
            continue
        langsys = s.DefaultLangSys
        for lr in s.LangSysRecord:
            if lr.LangSysTag == "JAN ":
                langsys = lr.LangSys
        if langsys is None:
            continue
        indices = list(langsys.FeatureIndex)
        if langsys.ReqFeatureIndex != 0xFFFF:
            indices.append(langsys.ReqFeatureIndex)
        return sorted({i for f in indices if gsub.FeatureList.FeatureRecord[f].FeatureTag == feature
                       for i in gsub.FeatureList.FeatureRecord[f].Feature.LookupListIndex})
    return sorted({i for fr in gsub.FeatureList.FeatureRecord if fr.FeatureTag == feature
                   for i in fr.Feature.LookupListIndex})


def substitutions(font, feature: str) -> dict[str, str]:
    gsub = font["GSUB"].table
    indices = lookups_for(gsub, feature)
    passes = []
    for index in indices:
        lookup = gsub.LookupList.Lookup[index]
        mapping: dict[str, str] = {}
        for sub in lookup.SubTable:
            real = sub.ExtSubTable if lookup.LookupType == 7 else sub
            if getattr(real, "LookupType", lookup.LookupType) == 1 and hasattr(real, "mapping"):
                for k, v in real.mapping.items():
                    mapping.setdefault(k, v)
        passes.append(mapping)
    sources = sorted({k for p in passes for k in p}, key=font.getGlyphID)
    out: dict[str, str] = {}
    for source in sources:
        glyph = source
        for p in passes:
            glyph = p.get(glyph, glyph)
        if glyph != source:
            out[source] = glyph
    return out


def main() -> int:
    from fontTools.ttLib import TTFont  # type: ignore  # noqa: PLC0415

    font = TTFont(str(FONT))
    gid = font.getGlyphID
    cmap = font.getBestCmap()
    vmtx = font["vmtx"]
    os2 = font["OS/2"]
    hhea = font["hhea"]
    vert = substitutions(font, "vert")
    locl = substitutions(font, "locl")
    vo = orientation()

    blocks = re.findall(r'<div class="block" id="(\w+)">([^<]+)</div>', PAGE.read_text(encoding="utf-8"))
    chars: list[str] = []
    # Where each character first stands, as both pictures lay it out: ten
    # cells to a column, columns counted from the right.
    where: dict[str, str] = {}
    for name, s in blocks:
        for i, ch in enumerate(s):
            if ch not in chars:
                chars.append(ch)
                where[ch] = f"{name}, column {i // 10 + 1} from the right, cell {i % 10 + 1} from the top"

    lines = [f"metrics {font['head'].unitsPerEm} {hhea.ascent} {hhea.descent} {os2.sTypoAscender} "
             f"{os2.sTypoDescender} {len(font.getGlyphOrder())}"]
    named: set[int] = set()
    for cp in [ord(c) for c in chars] + EXTRA:
        glyph = cmap.get(cp)
        lines.append(f"cmap {cp:X} {gid(glyph) if glyph else 0}")
        if glyph:
            named.add(gid(glyph))
    for source, target in vert.items():
        lines.append(f"vert {gid(source)} {gid(target)}")
        named.update((gid(source), gid(target)))
    for source, target in locl.items():
        lines.append(f"locl {gid(source)} {gid(target)}")
        named.update((gid(source), gid(target)))
    order = font.getGlyphOrder()
    hmtx = font["hmtx"]
    for g in sorted(named):
        advance, tsb = vmtx[order[g]]
        lines.append(f"vmtx {g} {advance} {tsb}")
        lines.append(f"hmtx {g} {hmtx[order[g]][0]}")
    expect = "\n".join(lines) + "\n"

    # The judgement list: what a column draws differently from a row.
    previous: dict[str, str] = {}
    if JUDGEMENT.exists():
        for line in JUDGEMENT.read_text(encoding="utf-8").splitlines():
            if line and not line.startswith("#") and "\t" in line:
                glyph, rest = line.split("\t", 1)
                previous[glyph] = rest.split("\t", 1)[0]
    header = [
        "# Spec 025 SC-002: the widget's vertical glyph forms judged against the browser's.",
        "#",
        "# One line per DISTINCT character of tests/data/jtext/reference.html whose column form",
        "# differs from its row form, in the order they first appear - not cell by cell: ・ has no",
        "# line of its own, for one. Each line says where to look: the set (jtext-compare-<set>.png),",
        "# the column counted from the right and the cell from the top, where it first stands.",
        "#",
        "# The characters listed are those whose column form is the font's own vertical",
        "# glyph (vert), or turned (Unicode's",
        "# vertical orientation, UTR #50) - generated by tools/check_vertical_forms.py, which",
        "# keeps the verdicts:",
        "#",
        "#   <glyph><TAB><unjudged|matches|differs>[<TAB># what differs, or why it matches]",
        "#",
        "# Judged by a person, the widget's capture beside the browser's",
        "# (tools/render_jtext_reference.py --compare). kaiwa_jtext/vertical_column_<name>",
        "# fails until every character of its set here says `matches` (T031, T036).",
        "",
    ]
    rows = []
    for ch in chars:
        cp = ord(ch)
        glyph = cmap.get(cp)
        o = vo.get(cp, "R")
        if not glyph:
            continue
        if glyph in locl:
            glyph = locl[glyph]
        if o == "R":
            how = "turned (R)"
        elif glyph in vert:
            how = f"font's vertical glyph ({o})"
        elif o == "Tr":
            how = "turned (Tr, no vertical glyph)"
        else:
            continue
        rows.append(f"{ch}\t{previous.get(ch, 'unjudged')}\t# U+{cp:04X} {how}; {where[ch]}")
    judgement = "\n".join(header + rows) + "\n"

    stale = []
    for path, text in ((EXPECT, expect), (JUDGEMENT, judgement)):
        current = path.read_text(encoding="utf-8") if path.exists() else ""
        if current != text:
            stale.append(path)
            if "--check" not in sys.argv:
                path.write_text(text, encoding="utf-8", newline="\n")
                print("written", path.relative_to(ROOT))
    print(f"vert {len(vert)} substitutions; {len(rows)} characters to judge")
    if "--check" in sys.argv and stale:
        print("check_vertical_forms: stale:", ", ".join(str(p.relative_to(ROOT)) for p in stale))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
