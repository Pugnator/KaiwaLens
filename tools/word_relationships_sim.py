#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Measure the word-relationship data before any band constant is chosen.

specs/021-word-relationships, task T001. The constitution (I) says tuning
numbers come from a simulation over the real corpus, not from taste; this
is that simulation. It reports, per JLPT level:

  homophone groups      readings shared by >=2 distinct entries that each
                        have a kanji written form (research R1), containing
                        at least one word of the level
  dealable              groups where some member has a gloss no other
                        member carries (the fairness rule, R7)
  mean group size       members per group
  fairness rejections   (target, gloss) pairs rejected because a rival
                        shares the gloss
  antonym pairs         SenseElement.ant references resolving to an entry,
                        and how many have both sides JLPT-listed
  band fill             for the R6 resemblance score, how many candidate
                        pairs fall in each proposed band

Usage:
  python tools/word_relationships_sim.py [--db PATH] [--levels 5,4,3,2,1]

Output is a markdown table; paste it into research.md §R11.
"""
import argparse
import os
import random
import sqlite3
import sys
from collections import defaultdict

DEFAULT_DB = os.path.join('build', 'bin', 'db', 'corpus.db3')
KIND_KEYS = (('noun', 0), ('verb', 1), ('adjectiv', 2), ('adverb', 3), ('expression', 4))


def kinds_of(pos_rows):
    bits = 0
    for p in pos_rows:
        pl = p.lower()
        for key, bit in KIND_KEYS:
            if key in pl:
                bits |= 1 << bit
    return bits


def word_similarity(a, b):
    """R6: 0.6 kanji Jaccard + 0.3 reading overlap + 0.1 same kind."""
    ka, kb = a['kanji'], b['kanji']
    if ka or kb:
        inter = sum(min(ka.count(c), kb.count(c)) for c in set(ka))
        union = len(ka) + len(kb) - inter
        jac = inter / union if union else 0.0
    else:
        jac = 0.0
    ra, rb = a['reading'], b['reading']
    if ra and ra == rb:
        ro = 1.0
    elif len(ra) >= 2 and len(rb) >= 2 and (ra[:2] == rb[:2] or ra[-2:] == rb[-2:]):
        ro = 0.5
    else:
        ro = 0.0
    same_kind = 1.0 if (a['kinds'] & b['kinds']) else 0.0
    return 0.6 * jac + 0.3 * ro + 0.1 * same_kind


def is_kanji(ch):
    o = ord(ch)
    return 0x4E00 <= o <= 0x9FFF or 0x3400 <= o <= 0x4DBF


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--db', default=DEFAULT_DB)
    ap.add_argument('--levels', default='5,4,3,2,1')
    ap.add_argument('--sample', type=int, default=400, help='words per level for band fill')
    args = ap.parse_args()
    levels = [int(x) for x in args.levels.split(',')]

    c = sqlite3.connect(args.db)
    q = lambda s, *a: c.execute(s, a).fetchall()

    # JLPT words -> entries (surface or reading), with level
    jl = defaultdict(set)  # entry_id -> set(levels)
    for lvl, eid in q("""
        SELECT j.level, k.entry_id FROM JLPT j JOIN KanjiElement k ON k.keb=j.word
        UNION
        SELECT j.level, r.entry_id FROM JLPT j JOIN ReadElement r ON r.reb=j.word"""):
        jl[eid].add(lvl)
    jlpt_words = {w for (w,) in q("SELECT word FROM JLPT")}

    print("## Homophone groups (R1) and dealability (R7)\n")
    print("| level | groups | dealable | mean size | fairness rejections |")
    print("|---|---:|---:|---:|---:|")
    for lvl in levels:
        level_entries = {e for e, ls in jl.items() if lvl in ls}
        # readings shared by >=2 distinct kanji-form entries, containing a level entry
        rows = q("""
            WITH kf AS (SELECT DISTINCT entry_id FROM KanjiElement)
            SELECT r.reb, r.entry_id FROM ReadElement r JOIN kf ON kf.entry_id=r.entry_id""")
        by_reading = defaultdict(set)
        for reb, eid in rows:
            by_reading[reb].add(eid)
        groups = {reb: eids for reb, eids in by_reading.items()
                  if len(eids) >= 2 and (eids & level_entries)}
        dealable = 0
        rejections = 0
        sizes = []
        for reb, eids in groups.items():
            sizes.append(len(eids))
            glosses = {}
            for eid in eids:
                glosses[eid] = {g.lower() for (g,) in q(
                    "SELECT gloss FROM GLOSS WHERE entry_id=? AND g_lang='eng' ORDER BY ID", eid)}
            ok = False
            for eid in eids:
                others = set().union(*(glosses[o] for o in eids if o != eid)) if len(eids) > 1 else set()
                for g in glosses[eid]:
                    if g in others:
                        rejections += 1
                    else:
                        ok = True
                        break
                if ok:
                    break
            dealable += 1 if ok else 0
        mean = (sum(sizes) / len(sizes)) if sizes else 0.0
        print("| N%d | %d | %d | %.2f | %d |" % (lvl, len(groups), dealable, mean, rejections))

    print("\n## Antonyms (R2)\n")
    cells = q("SELECT entry_id, ant FROM SenseElement WHERE ant<>''")
    refs = resolved = both = 0
    for eid, cell in cells:
        for tok in cell.split("\n"):
            refs += 1
            word = tok.split("・")[0]
            hit = q("SELECT entry_id FROM KanjiElement WHERE keb=? UNION SELECT entry_id FROM ReadElement WHERE reb=? LIMIT 1", word, word)
            if hit:
                resolved += 1
                src = [s for (s,) in q("SELECT keb FROM KanjiElement WHERE entry_id=?", eid)] + \
                      [s for (s,) in q("SELECT reb FROM ReadElement WHERE entry_id=?", eid)]
                if word in jlpt_words and any(s in jlpt_words for s in src):
                    both += 1
    print("| references | resolve | both sides JLPT |")
    print("|---:|---:|---:|")
    print("| %d | %d | %d |" % (refs, resolved, both))

    print("\n## Band fill for the R6 resemblance score\n")
    bands = {'easy [0.20,0.55]': (0.20, 0.55), 'normal [0.35,1.0]': (0.35, 1.0), 'hard [0.55,1.0]': (0.55, 1.0)}
    print("| level | pairs scored | " + " | ".join(bands) + " | same-kind share |")
    print("|---|---:|" + "---:|" * len(bands) + "---:|")
    rnd = random.Random(21)
    for lvl in levels:
        eids = sorted(e for e, ls in jl.items() if lvl in ls)
        rnd.shuffle(eids)
        eids = eids[:args.sample]
        feats = []
        for eid in eids:
            keb = q("SELECT keb FROM KanjiElement WHERE entry_id=? LIMIT 1", eid)
            reb = q("SELECT reb FROM ReadElement WHERE entry_id=? LIMIT 1", eid)
            pos = [p for (p,) in q("SELECT pos FROM POS WHERE entry_id=?", eid)]
            surface = keb[0][0] if keb else (reb[0][0] if reb else '')
            feats.append({'kanji': [ch for ch in surface if is_kanji(ch)],
                          'reading': reb[0][0] if reb else '', 'kinds': kinds_of(pos)})
        counts = {k: 0 for k in bands}
        same_kind = 0
        n = 0
        for i in range(len(feats)):
            for j in range(i + 1, len(feats)):
                s = word_similarity(feats[i], feats[j])
                n += 1
                if feats[i]['kinds'] & feats[j]['kinds']:
                    same_kind += 1
                for k, (lo, hi) in bands.items():
                    if lo <= s <= hi:
                        counts[k] += 1
        share = (same_kind / n * 100) if n else 0.0
        print("| N%d | %d | " % (lvl, n) + " | ".join(str(counts[k]) for k in bands) + " | %.0f%% |" % share)

    print("\nNumbers above are measurements; the band edges are the [H] candidates from research R6.")
    return 0


if __name__ == '__main__':
    sys.exit(main())
