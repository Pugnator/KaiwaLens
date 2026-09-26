#!/usr/bin/env python3
"""Build fonts/KaiwaFallback-Regular.ttf: what the Japanese font lacks.

Noto Sans JP covers every reading and kanji the dictionaries hold, but the
example sentences and glosses also carry Latin, Greek and Cyrillic beyond it
(ı ə š ѣ ў ϕ), a little Arabic, Hebrew, Ethiopic and Devanagari, symbols and
math (₂ ₪ ♘ ℝ 𝑥), and some kanji Japanese fonts do not draw (枫 卐). Measured
on the corpus: 234 distinct characters, 910 occurrences.

The fallback is:
- Noto Sans, whole: every Latin, Greek and Cyrillic glyph it has, since that
  is where the English and Russian text lives and a subset would only move
  the gap to the next word;
- for every other character the corpus uses and neither font has, the first
  Noto family that draws it, cut down to exactly those characters - the full
  Korean and Chinese families would add tens of megabytes for a few dozen
  characters.

Layout tables (GSUB, GPOS, GDEF) are dropped: ImGui applies none, and Arabic,
Hebrew and Devanagari draw as glyphs but unshaped - no joining, no
right-to-left order. Hinting instructions are dropped: FreeType autohints.
The line metrics are set to Noto Sans JP's, so ImGui (which sizes a font by
its line) draws both at the same em.

    python tools/build_fallback_font.py [--corpus build/bin/db/corpus.db3]

Sources are downloaded once into build/font-sources/ from google/fonts (all
SIL Open Font License 1.1, no reserved names); the result and its manifest
(fonts/KaiwaFallback-SOURCES.txt) are committed.
"""
from __future__ import annotations

import pathlib
import sqlite3
import sys
import unicodedata
import urllib.parse
import urllib.request
from collections import Counter

from fontTools import subset
from fontTools.merge import Merger
from fontTools.ttLib import TTFont
from fontTools.ttLib.scaleUpem import scale_upem
from fontTools.varLib import instancer

ROOT = pathlib.Path(__file__).resolve().parent.parent
CACHE = ROOT / "build" / "font-sources"
JP = ROOT / "fonts" / "NotoSansJP-Regular.ttf"
OUT = ROOT / "fonts" / "KaiwaFallback-Regular.ttf"
MANIFEST = ROOT / "fonts" / "KaiwaFallback-SOURCES.txt"
RAW = "https://raw.githubusercontent.com/google/fonts/main/ofl/"

BASE = ("notosans", "NotoSans[wdth,wght].ttf")
# Asked in this order for anything Noto Sans lacks.
FAMILIES = [
    ("notosansmath", "NotoSansMath-Regular.ttf"),
    ("notosanssymbols", "NotoSansSymbols[wght].ttf"),
    ("notosanssymbols2", "NotoSansSymbols2-Regular.ttf"),
    ("notosansarabic", "NotoSansArabic[wdth,wght].ttf"),
    ("notosanshebrew", "NotoSansHebrew[wdth,wght].ttf"),
    ("notosansethiopic", "NotoSansEthiopic[wdth,wght].ttf"),
    ("notosansdevanagari", "NotoSansDevanagari[wdth,wght].ttf"),
    ("notosanstifinagh", "NotoSansTifinagh-Regular.ttf"),
    ("notosanskr", "NotoSansKR[wght].ttf"),
    ("notosanssc", "NotoSansSC[wght].ttf"),
    ("notosanstc", "NotoSansTC[wght].ttf"),
    # Monochrome outlines: ImGui draws a glyph in the text's colour, and a
    # colour-emoji font's bitmaps or layers would need a colour pipeline.
    ("notoemoji", "NotoEmoji[wght].ttf"),
]

# The tables every part is reduced to before the merge: fontTools merges a
# table only when every part has it, in a comparable version.
KEEP = {"head", "hhea", "maxp", "OS/2", "hmtx", "cmap", "glyf", "loca", "name", "post"}

QUERIES = [
    "select keb from KanjiElement", "select reb from ReadElement", "select literal from KanjiDict",
    "select example from TatoebaJPNExamples", "select example from TatoebaENGExamples",
    "select example from TatoebaRUSExamples",
    "select gloss from GLOSS where g_lang in ('eng','rus') or g_lang is null or g_lang=''",
    "select translation from KanjiDictMeaning",
]
# Drawn by the glyph-alias loader as spaces or nothing (glyph_alias_loader.cc).
INKLESS = set(range(0x2000, 0x200B)) | {0x202F, 0x205F, 0x200B, 0x200C, 0x200D, 0x200E, 0x200F, 0x2028, 0x2029,
                                        0x202A, 0x202B, 0x202C, 0x202D, 0x202E, 0x2060, 0x2061, 0x2062, 0x2063,
                                        0x2064, 0x2066, 0x2067, 0x2068, 0x2069, 0xFE0E, 0xFE0F, 0xFEFF,
                                        0x09, 0x0A, 0x0D}


def fetch(directory: str, name: str) -> pathlib.Path:
    CACHE.mkdir(parents=True, exist_ok=True)
    target = CACHE / name
    if not target.exists():
        url = RAW + directory + "/" + urllib.parse.quote(name)
        print("downloading", url)
        urllib.request.urlretrieve(url, target)
    return target


def static(path: pathlib.Path) -> TTFont:
    """The regular, normal-width instance of a (possibly variable) font."""
    font = TTFont(str(path))
    if "fvar" in font:
        axes = {a.axisTag: a.defaultValue for a in font["fvar"].axes}
        axes.update({k: v for k, v in (("wght", 400), ("wdth", 100)) if k in axes})
        font = instancer.instantiateVariableFont(font, axes)
    return font


def cut(font: TTFont, codepoints: set[int] | None) -> TTFont:
    """@p font down to @p codepoints (None: all it maps), without layout or hinting."""
    options = subset.Options()
    options.layout_features = []
    options.drop_tables += ["GSUB", "GPOS", "GDEF", "BASE", "JSTF", "MATH", "STAT", "meta", "DSIG"]
    options.hinting = False
    options.notdef_outline = True
    options.name_IDs = ["*"]
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=codepoints if codepoints is not None else font.getBestCmap().keys())
    subsetter.subset(font)
    for tag in list(font.keys()):
        if tag != "GlyphOrder" and tag not in KEEP:
            del font[tag]
    # Comparable versions: post without glyph names, OS/2 version 4.
    font["post"].formatType = 3.0
    font["post"].extraNames = []
    font["post"].mapping = {}
    os2 = font["OS/2"]
    if os2.version < 4:
        for field, value in (("ulCodePageRange1", 0), ("ulCodePageRange2", 0), ("sxHeight", 0), ("sCapHeight", 0),
                             ("usDefaultChar", 0), ("usBreakChar", 32), ("usMaxContext", 0)):
            if not hasattr(os2, field):
                setattr(os2, field, value)
        os2.version = 4
    elif os2.version > 4:
        os2.version = 4
    return font


def corpus_needs(corpus: pathlib.Path, have: set[int]) -> Counter:
    c = sqlite3.connect(f"file:{corpus}?mode=ro", uri=True)
    need: Counter = Counter()
    for query in QUERIES:
        for (text,) in c.execute(query):
            for ch in text or "":
                cp = ord(ch)
                if cp not in have and cp not in INKLESS:
                    need[cp] += 1
    return need


def main() -> int:
    corpus = ROOT / "build" / "bin" / "db" / "corpus.db3"
    if "--corpus" in sys.argv:
        corpus = pathlib.Path(sys.argv[sys.argv.index("--corpus") + 1])
    jp = TTFont(str(JP))
    jp_cmap = set(jp.getBestCmap())

    base_path = fetch(*BASE)
    base = static(base_path)
    base_cmap = set(base.getBestCmap())
    need = corpus_needs(corpus, jp_cmap | base_cmap)
    print(f"beyond Noto Sans JP and Noto Sans: {len(need)} characters, {sum(need.values())} occurrences")

    # Format characters stay out of the font: Noto Sans draws direction
    # marks visibly and gives the word joiner a 600-unit width, where in
    # running text they are nothing - the glyph-alias loader draws them so.
    format_chars = {cp for cp in base_cmap if unicodedata.category(chr(cp)) in ("Cf", "Zl", "Zp")}
    parts = [(BASE[1], cut(base, base_cmap - format_chars), len(base_cmap - jp_cmap - format_chars))]
    remaining = set(need)
    for directory, name in FAMILIES:
        if not remaining:
            break
        font = static(fetch(directory, name))
        take = remaining & set(font.getBestCmap())
        if not take:
            continue
        remaining -= take
        parts.append((name, cut(font, take), len(take)))
        print(f"  {name}: {len(take)}")
    if remaining:
        print("no Noto family draws:", " ".join(f"U+{cp:04X}" for cp in sorted(remaining)))

    # One units-per-em for the merge: Noto's is 1000 but for Noto Emoji
    # (2048), which is scaled to it.
    for _, font, _ in parts:
        if font["head"].unitsPerEm != 1000:
            scale_upem(font, 1000)
    staging = []
    for i, (_, font, _) in enumerate(parts):
        path = CACHE / f"part{i}.ttf"
        font.save(str(path))
        staging.append(str(path))
    merged = Merger().merge(staging)

    # Noto Sans JP's line, so ImGui - which scales a font by ascender minus
    # descender - draws both at the same em.
    hhea, os2 = jp["hhea"], jp["OS/2"]
    merged["hhea"].ascent, merged["hhea"].descent, merged["hhea"].lineGap = hhea.ascent, hhea.descent, hhea.lineGap
    m_os2 = merged["OS/2"]
    m_os2.sTypoAscender, m_os2.sTypoDescender, m_os2.sTypoLineGap = (
        os2.sTypoAscender, os2.sTypoDescender, os2.sTypoLineGap)
    m_os2.usWinAscent, m_os2.usWinDescent = os2.usWinAscent, os2.usWinDescent
    # And the same answer to "which box is the line": Noto Sans sets
    # USE_TYPO_METRICS (fsSelection bit 7), Noto Sans JP does not, and FreeType
    # sized the fallback by its typo box - a 42 px em beside the Japanese
    # font's 29 px, every Latin letter 45% too large.
    m_os2.fsSelection = (m_os2.fsSelection & ~(1 << 7)) | (os2.fsSelection & (1 << 7))
    name = merged["name"]
    for rec in list(name.names):
        if rec.nameID in (1, 3, 4, 6, 16, 17):
            name.removeNames(nameID=rec.nameID)
    name.setName("Kaiwa Fallback", 1, 3, 1, 0x409)
    name.setName("Kaiwa Fallback Regular", 4, 3, 1, 0x409)
    name.setName("KaiwaFallback-Regular", 6, 3, 1, 0x409)
    name.setName("Kaiwa Fallback: Noto Sans and parts of other Noto families", 3, 3, 1, 0x409)
    merged.save(str(OUT))

    covered = set(merged.getBestCmap())
    still = {cp for cp in need if cp not in covered}
    lines = [
        "KaiwaFallback-Regular.ttf - built by tools/build_fallback_font.py; do not edit, rebuild.",
        "Every part is from google/fonts (https://github.com/google/fonts), SIL Open Font License 1.1",
        "(fonts/OFL.txt), with no Reserved Font Name; the merged font is a Modified Version under it.",
        "",
        f"{'part':34s} characters",
    ]
    lines += [f"{name:34s} {count}" for name, _, count in parts]
    lines += ["", f"size {OUT.stat().st_size} bytes; {len(covered)} code points",
              f"corpus characters beyond Noto Sans JP still undrawn: {len(still)} "
              + " ".join(f"U+{cp:04X}" for cp in sorted(still))]
    MANIFEST.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
