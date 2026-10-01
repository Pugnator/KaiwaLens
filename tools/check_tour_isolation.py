#!/usr/bin/env python3
"""The tour uses nothing live (spec 031 FR-002, research R11).

The tour draws a pretend screen from a mock set. It must not capture the
screen, recognise text, ask the dictionaries or any database, register
shortcuts, speak, translate or reach the network - and the way it could
start to is by including the header of something that does. This finds
every such include in the tour's files.

    python tools/check_tour_isolation.py             # exit 1 on any finding
    python tools/check_tour_isolation.py --self-test

Why an include check and not a link check (as research R11 first had it):
the tour links the core for its settings, its logger and the stroke-path
parser, and the core also holds the dictionaries, so a link cannot fail on
a dictionary call. An include is where a live dependency enters the source;
forbidding the headers keeps it out, and names the line that let it in.

The files checked are the tour's own (src/kaiwa_app/tour/) and the drawing
the real screens share with it (spec 031 contracts/drawing-seams.md), added
to SHARED_DRAWING as each is split out.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOUR_DIR = "src/kaiwa_app/tour"

# The real screens' drawing, split from their live sources so the tour can
# draw with it (T012-T016). Each must keep the same rule.
SHARED_DRAWING: list[str] = [
    "src/kaiwa_app/card_body.hh",
    "src/kaiwa_app/card_body.cc",
    "src/kaiwa_app/card_pitch.hh",
    "src/kaiwa_app/card_pitch.cc",
    "src/kaiwa_app/kanji_stroke_draw.hh",
    "src/kaiwa_app/kanji_stroke_draw.cc",
    "src/kaiwa_app/popup_draw.hh",
    "src/kaiwa_app/popup_draw.cc",
    "src/kaiwa_app/reading_strip_window.hh",
    "src/kaiwa_app/reading_strip_window.cc",
    "src/kaiwa_app/word_examples.hh",
]

# Headers through which something live is reached. A pattern matches the
# include's path; the reason is what the finding says.
FORBIDDEN = [
    (r"(^|/)kaiwa_snippet\.hh$", "the snippet processor: OCR results and lookups"),
    (r"(^|/)dict_search\.hh$", "the dictionaries"),
    (r"(^|/)dicts/", "the dictionaries"),
    (r"(^|/)(jmdict|kanjidic|unidic)[a-z_]*\.hh$", "the dictionaries"),
    (r"sqlite", "a database"),
    (r"SQLiteCpp", "a database"),
    (r"(^|/)luabind/", "Lua: the grammar engine"),
    (r"(^|/)nihongo/grammar/", "the grammar engine"),
    (r"(^|/)ocr[/_]", "text recognition"),
    (r"(^|/)OCRManager", "text recognition"),
    (r"(^|/)speech(_system)?\.hh$", "speech"),
    (r"(^|/)hotkeys\.hh$", "system-wide shortcuts"),
    (r"(^|/)kaiwa/platform/(capture|hotkeys?|screen_capture|portal)", "the platform's capture and shortcuts"),
    (r"(^|/)translation_worker\.hh$", "translation"),
    (r"(^|/)flashcard_save\.hh$", "Anki"),
    (r"(^|/)anki", "Anki"),
    (r"curl", "the network"),
    (r"(^|/)watch_window\.hh$", "the live Watch screen"),
    (r"(^|/)word_info_window\.hh$", "the live card (draw with card_body.hh)"),
    (r"(^|/)ocr_popups\.hh$", "the live popups (draw with popup_draw.hh)"),
]

# One include a file may make although its header is forbidden, with why.
ALLOWED = {
    ("src/kaiwa_app/tour/tour_keys.cc", "kaiwa/platform/hotkeys.hh"):
        "parseCombo only: it reads the binding's text and registers nothing",
}

INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')
SOURCE_EXT = {".cc", ".hh", ".h", ".cpp", ".hpp", ".inc"}


def findings_in(text: str, name: str) -> list[str]:
    found = []
    for number, line in enumerate(text.splitlines(), start=1):
        m = INCLUDE.match(line)
        if not m:
            continue
        path = m.group(1)
        if (name, path) in ALLOWED:
            continue
        for pattern, reason in FORBIDDEN:
            if re.search(pattern, path):
                found.append(f"{name}:{number}: includes {path} - {reason}")
                break
    return found


def files() -> list[Path]:
    out = sorted(p for p in (ROOT / TOUR_DIR).rglob("*") if p.suffix in SOURCE_EXT)
    for rel in SHARED_DRAWING:
        p = ROOT / rel
        if not p.exists():
            raise SystemExit(f"check_tour_isolation: {rel} is listed but does not exist")
        out.append(p)
    return out


def self_test() -> int:
    bad = '#include "kaiwa_snippet.hh"\n#include <dict_search.hh>\n#include "nihongo/grammar/stemmer.hh"\n'
    good = '#include "tour/tour_mock.hh"\n#include "nihongo/kanji_strokes.hh"\n#include "settings/manager.hh"\n'
    planted = findings_in(bad, "planted.cc")
    clean = findings_in(good, "clean.cc")
    ok = len(planted) == 3 and not clean
    commented = findings_in('// #include "kaiwa_snippet.hh"\n', "comment.cc")
    ok = ok and not commented
    print("self-test:", "pass" if ok else f"FAIL planted={planted} clean={clean} commented={commented}")
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    checked = files()
    all_findings = []
    for path in checked:
        all_findings += findings_in(path.read_text(encoding="utf-8"), path.relative_to(ROOT).as_posix())
    for finding in all_findings:
        print(finding)
    print(f"tour isolation: {len(checked)} files, {len(all_findings)} finding(s)")
    return 1 if all_findings else 0


if __name__ == "__main__":
    sys.exit(main())
