#!/usr/bin/env python3
"""Is a kanji a knowledge component, and is there enough shared evidence to pool?

Two questions that decide whether REPETITION-DESIGN.md §10.1 is a good idea or
a subtle way to corrupt the review evidence, answered from the corpus rather
than from argument.

  1. Does a kanji carry the SAME reading across the words it appears in?
     If 生 is セイ in one compound and ショウ in another, pooling review
     evidence under "生" merges two different facts.

  2. How many words in a learner-sized vocabulary share a kanji at all?
     Pooling that is structurally available across all of JMdict may still be
     unavailable inside the few hundred words a person actually has.

Usage:
    python tools/component_evidence.py [path/to/corpus.db3]

Reads only; writes nothing. Takes a few seconds.
"""
import collections
import statistics
import sys

try:
    import sqlite3
except ImportError:  # pragma: no cover
    sys.exit("sqlite3 is required")

DEFAULT_DB = r"build/kotoba_corpus.db3"

KATA_TO_HIRA = lambda s: "".join(
    chr(ord(ch) - 0x60) if 0x30A1 <= ord(ch) <= 0x30F6 else ch for ch in s
)

# The sound changes a compound applies to its parts. Not exhaustive - enough
# that a failure to align is usually a real mismatch (kun reading, ateji,
# irregular) rather than a rule this script is missing.
VOICE = {"か": "が", "き": "ぎ", "く": "ぐ", "け": "げ", "こ": "ご",
         "さ": "ざ", "し": "じ", "す": "ず", "せ": "ぜ", "そ": "ぞ",
         "た": "だ", "ち": "ぢ", "つ": "づ", "て": "で", "と": "ど",
         "は": "ば", "ひ": "び", "ふ": "ぶ", "へ": "べ", "ほ": "ぼ"}
HALF = {"は": "ぱ", "ひ": "ぴ", "ふ": "ぷ", "へ": "ぺ", "ほ": "ぽ"}


def first_forms(r):
    """What the FIRST kanji's reading may surface as (sokuon)."""
    out = {r}
    if r and r[-1] in "くきちつ":
        out.add(r[:-1] + "っ")
    return out


def second_forms(r):
    """What the SECOND kanji's reading may surface as (rendaku, handakuon)."""
    out = {r}
    if r:
        if r[0] in VOICE:
            out.add(VOICE[r[0]] + r[1:])
        if r[0] in HALF:
            out.add(HALF[r[0]] + r[1:])
    return out


def is_kanji_pair(s):
    return len(s) == 2 and all(0x4E00 <= ord(ch) <= 0x9FFF for ch in s)


def priority(cell):
    """JMdict's own frequency tags, collapsed to one ordinal."""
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


def main(db_path):
    con = sqlite3.connect(db_path)
    q = lambda s: list(con.execute(s))

    on = collections.defaultdict(set)
    for lit, rd in q("SELECT k.literal, o.read FROM KanjiDict k "
                     "JOIN KanjiDictOn o ON o.kanjiID = k.ID"):
        on[lit].add(KATA_TO_HIRA(rd))

    words = [(keb, reb) for keb, reb in
             q("SELECT ke.keb, re.reb FROM KanjiElement ke "
               "JOIN ReadElement re ON re.entry_id = ke.entry_id "
               "WHERE LENGTH(ke.keb) = 2")
             if is_kanji_pair(keb)]

    took = collections.defaultdict(collections.Counter)
    aligned = 0
    for keb, reb in words:
        hit = None
        for ra in on.get(keb[0], ()):
            for va in first_forms(ra):
                if not reb.startswith(va):
                    continue
                rest = reb[len(va):]
                for rb in on.get(keb[1], ()):
                    if rest in second_forms(rb):
                        hit = (ra, rb)
                        break
                if hit:
                    break
            if hit:
                break
        if hit:
            aligned += 1
            took[keb[0]][hit[0]] += 1
            took[keb[1]][hit[1]] += 1

    print(f"two-kanji words with a reading : {len(words)}")
    print(f"aligned as ON+ON               : {aligned} ({aligned * 100 // max(1, len(words))}%)")
    print("  the rest are kun, irregular or ateji, and this analysis says")
    print("  nothing about them - see REPETITION-DESIGN.md §10.1 'what this misses'")

    pooled = {k: c for k, c in took.items() if sum(c.values()) >= 3}
    single = [k for k, c in pooled.items() if len(c) == 1]
    multi = [k for k, c in pooled.items() if len(c) > 1]
    print()
    print("=== 1. Does a kanji carry one reading? (kanji seen in >=3 compounds) ===")
    print(f"  kanji                 : {len(pooled)}")
    print(f"  one reading throughout: {len(single)} ({len(single) * 100 // max(1, len(pooled))}%)")
    print(f"  more than one         : {len(multi)}")
    if multi:
        dom = sorted(took[k].most_common(1)[0][1] / sum(took[k].values()) for k in multi)
        split = [d for d in dom if d < 0.8]
        print(f"  of those, dominant reading covers a median {statistics.median(dom) * 100:.0f}%")
        print(f"  GENUINELY SPLIT (<80% dominant): {len(split)}"
              f" = {len(split) * 100 // max(1, len(pooled))}% of pooled kanji")
        print("  worst:")
        for k in sorted(multi, key=lambda k: took[k].most_common(1)[0][1] / sum(took[k].values()))[:6]:
            c = took[k]
            print(f"    {k}  " + "  ".join(f"{r}x{n}" for r, n in c.most_common(4))
                  + f"  (n={sum(c.values())})")

    print()
    print("=== 2. Is there shared evidence at a learner's vocabulary size? ===")
    best = collections.defaultdict(int)
    for keb, pri in q("SELECT keb, ke_pri FROM KanjiElement WHERE LENGTH(keb) = 2"):
        if is_kanji_pair(keb):
            best[keb] = max(best[keb], priority(pri))
    ranked = [w for w, _ in sorted(best.items(), key=lambda kv: -kv[1])]

    print(f"  {'vocab':>6} {'shares a kanji':>16} {'median partners':>16}")
    for n in (100, 300, 500, 1000, 2000, 5000):
        vocab = ranked[:n]
        by_kanji = collections.defaultdict(set)
        for w in vocab:
            by_kanji[w[0]].add(w)
            by_kanji[w[1]].add(w)
        partners = [len((by_kanji[w[0]] | by_kanji[w[1]]) - {w}) for w in vocab]
        shared = sum(1 for p in partners if p)
        print(f"  {n:>6} {shared * 100 // len(vocab):>15}% {statistics.median(partners):>16.0f}")
    print("  'partners' = other words in the queue carrying evidence about one")
    print("  of this word's kanji.")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_DB)
