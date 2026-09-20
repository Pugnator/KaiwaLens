#!/usr/bin/env python3
"""Every loanword/native pair the Say It In Japanese mode would deal, as JSON.

The game derives its pairs from shared English glosses (KotobaBattle::Impl::
buildGairaigoPool). That is a heuristic, and GAME-VIABILITY-REVIEW.md found
its own header example wrong. This script reproduces the builder's rules
exactly against the corpus and writes the whole pool out so a person can
check and correct it. The corrected file is what the mode should load.

Usage:
    python tools/gairaigo_pairs.py [corpus.db3] [out.json]

Rules, mirrored from the C++ (any drift here is a bug in this file):
  - loanword: a reading-only entry (no kanji form), all katakana, not
    mimetic, a common noun, with two or more English senses
  - native: the common noun with a kanji form sharing the most senses,
    frequency breaking ties, that also carries the loanword's PRIMARY sense
    and whose kanji form contains no katakana
"""
import collections
import json
import sqlite3
import sys

DEFAULT_DB = "build/kotoba_corpus.db3"
DEFAULT_OUT = "dicts/gairaigo/pairs.json"


def is_katakana(cp):
    return 0x30A0 <= cp <= 0x30FF or cp == 0x30FC or 0xFF66 <= cp <= 0xFF9F


def all_katakana(s):
    return bool(s) and all(is_katakana(ord(c)) for c in s)


def has_katakana(s):
    return any(is_katakana(ord(c)) for c in s)


def priority(cell):
    tier = nf = 0
    for tag in (cell or "").split("\n"):
        if tag in ("ichi1", "news1", "spec1", "gai1"):
            tier = max(tier, 100)
        elif tag in ("ichi2", "news2", "spec2", "gai2"):
            tier = max(tier, 50)
        elif tag.startswith("nf") and len(tag) > 2:
            try:
                b = int(tag[2:])
            except ValueError:
                continue
            if 1 <= b <= 48:
                nf = max(nf, 49 - b)
    return tier + nf


def main(db_path, out_path):
    con = sqlite3.connect(db_path)
    q = lambda s: list(con.execute(s))

    common = set()
    for sql in ("SELECT entry_id FROM KanjiElement WHERE ke_pri IS NOT NULL AND ke_pri != ''",
                "SELECT entry_id FROM ReadElement WHERE re_pri IS NOT NULL AND re_pri != ''"):
        common |= {r[0] for r in q(sql)}
    nouns = {eid for eid, pos in q("SELECT entry_id, pos FROM POS") if "noun" in (pos or "").lower()}
    mimetic = {eid for eid, m in q("SELECT entry_id, misc FROM MISC")
               if "onomatop" in (m or "").lower() or "mimet" in (m or "").lower()}
    kanji_of = {}
    for eid, keb in q("SELECT entry_id, keb FROM KanjiElement"):
        kanji_of.setdefault(eid, keb)  # emplace: first wins
    reading_of = {}
    for eid, reb in q("SELECT entry_id, reb FROM ReadElement"):
        reading_of.setdefault(eid, reb)

    usable = lambda eid: eid in nouns and eid in common

    senses = collections.defaultdict(set)
    order = collections.defaultdict(list)
    for eid, g in q("SELECT entry_id, gloss FROM GLOSS WHERE g_lang='eng' ORDER BY ID"):
        if not usable(eid) or not g:
            continue
        g = g.lower()
        if g not in senses[eid]:
            senses[eid].add(g)
            order[eid].append(g)

    loan_source = {}
    for eid, lang, wasei in q("SELECT entry_id, ls_lang, ls_wasei FROM SenseElement "
                              "WHERE (ls_lang IS NOT NULL AND ls_lang != '') OR (ls_wasei IS NOT NULL AND ls_wasei != '')"):
        loan_source.setdefault(eid, (lang or "", bool(wasei)))

    natives_by_sense = collections.defaultdict(list)
    for eid, keb in kanji_of.items():
        if usable(eid):
            for g in senses[eid]:
                natives_by_sense[g].append(eid)

    pri_cache = {}

    def score(eid):
        if eid not in pri_cache:
            keb = kanji_of.get(eid, "")
            cells = [c for (c,) in con.execute("SELECT ke_pri FROM KanjiElement WHERE entry_id=? AND keb=?", (eid, keb))]
            cells += [c for (c,) in con.execute("SELECT re_pri FROM ReadElement WHERE entry_id=?", (eid,))]
            pri_cache[eid] = max([priority(c) for c in cells] or [0])
        return pri_cache[eid]

    pairs = []
    for eid, reb in sorted(reading_of.items()):
        if eid in kanji_of or eid in mimetic or not usable(eid) or not all_katakana(reb):
            continue
        mine = senses[eid]
        if len(mine) < 2:
            continue
        best, best_overlap, considered = 0, 0, set()
        for g in sorted(mine):
            for nid in natives_by_sense.get(g, ()):
                if nid in considered:
                    continue
                considered.add(nid)
                shared = mine & senses[nid]
                if len(shared) > best_overlap or (len(shared) == best_overlap and best and score(nid) > score(best)):
                    best, best_overlap = nid, len(shared)
        primary = order[eid][0] if order[eid] else None
        if not best or primary is None or primary not in senses[best]:
            continue
        if has_katakana(kanji_of[best]):
            continue
        shared = sorted(mine & senses[best], key=lambda g: order[eid].index(g))
        lang, wasei = loan_source.get(eid, ("", False))
        pairs.append({
            "katakana": reb,
            "native": kanji_of[best],
            "native_reading": reading_of.get(best, ""),
            "shared_glosses": shared,
            "loanword_senses": order[eid][:4],
            "native_senses": order[best][:4],
            "source_language": lang,
            "wasei": wasei,
            # Filled by review. "ok" = deal it; "wrong" = never; "doubtful" =
            # not until a person has looked. `note` says why.
            "verdict": "",
            "note": "",
        })

    with open(out_path, "w", encoding="utf-8") as f:
        json.dump({"source": "tools/gairaigo_pairs.py over " + db_path, "pairs": pairs}, f,
                  ensure_ascii=False, indent=1)
    print(f"{len(pairs)} pairs -> {out_path}")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_DB, sys.argv[2] if len(sys.argv) > 2 else DEFAULT_OUT)
