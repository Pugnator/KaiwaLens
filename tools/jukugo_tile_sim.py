# -*- coding: utf-8 -*-
"""Two-sided tiles, solitaire, and the solo-word on-ramp (D21 evidence).

The field proposal (2026-08-27): "Can we introduce single kanji words
first? One kanji on a face, the second can be on the back. Probably it
can be more of a solitaire then."

This measures the proposal's three parts SEPARATELY, plus the on-ramp
reading of "single kanji words first" - a card whose kanji is itself a
JLPT word may be played ALONE (for less), with compounds as the better
play on top.

Three independent changes, measured separately so their effects can be
told apart:

  TWO-SIDED  each card carries two kanji (face and back); either may be
             played, but playing spends the whole card - a real domino
             tile's two ends, which is the thing our one-kanji card never
             had.
  SOLITAIRE  no opponent moving the table against you.
  BEGINNER   the world is built only from kanji that are THEMSELVES
             single-kanji JLPT words at the learner's level, so every
             card is a word the learner already owns.

Baseline is the current shipped game.
"""
import os
import random
import sqlite3
from collections import defaultdict

HAND = 5
WORLD = 36
COPIES, PER_COPY = 3, 3
SWAPS = 3
STALL = 8
DB = os.path.expandvars(r"%APPDATA%\KotobaBattle\db\corpus.db3")


def iskanji(c):
    return 0x3400 <= ord(c) <= 0x9FFF or 0xF900 <= ord(c) <= 0xFAFF


def load(level_floor=4):
    db = sqlite3.connect(DB)
    right, left, words = defaultdict(list), defaultdict(list), {}
    for lvl, w in db.execute("SELECT level, word FROM JLPT WHERE LENGTH(word)=2"):
        if not all(iskanji(c) for c in w) or w[0] == w[1] or (w[0], w[1]) in words:
            continue
        words[(w[0], w[1])] = lvl
        right[w[0]].append(w[1])
        left[w[1]].append(w[0])
    solo = {w for (w,) in db.execute(
        "SELECT word FROM JLPT WHERE LENGTH(word)=1 AND level>=?", (level_floor,))
        if iskanji(w)}
    return words, right, left, solo


def degree(right, left, k):
    return len(right.get(k, ())) + len(left.get(k, ()))


def grow_world(words, right, left, rng, allowed):
    pool = [k for k in right if 4 <= degree(right, left, k) <= 14
            and (allowed is None or k in allowed)]
    if not pool:
        return None
    table = rng.choice(pool)
    world = {table}
    while len(world) < WORLD:
        best, score_best = [], 0
        for k in world:
            for n in list(right.get(k, ())) + list(left.get(k, ())):
                if n in world or (allowed is not None and n not in allowed):
                    continue
                s = sum(((n, w) in words) + ((w, n) in words) for w in world)
                if s > score_best:
                    score_best, best = s, [n]
                elif s == score_best:
                    best.append(n)
        if not best:
            break
        world.add(rng.choice(best))
    return (table, world) if len(world) >= HAND * 2 + 3 else None


def build_deck(words, world, rng):
    deck = []
    for k in world:
        partners = sum(1 for w in world if (k, w) in words or (w, k) in words)
        deck.extend([k] * (1 + min(COPIES - 1, partners // PER_COPY)))
    rng.shuffle(deck)
    return deck


def playable(words, table, card):
    """A card is a tuple of kanji (1 for one-sided, 2 for two-sided)."""
    for c in card:
        if (c, table) in words or (table, c) in words:
            return c
    return None


def match(words, right, left, rng, allowed, two_sided, solitaire, solo_words=None):
    got = grow_world(words, right, left, rng, allowed)
    if not got:
        return None
    table, world = got
    deck = build_deck(words, world, rng)
    if two_sided:
        # Pair the deck into tiles: each tile is two kanji, either usable.
        tiles = [tuple(deck[i:i + 2]) for i in range(0, len(deck) - 1, 2)]
    else:
        tiles = [(k,) for k in deck]
    rng.shuffle(tiles)

    def draw(hand):
        if not tiles:
            return None
        fresh = [i for i, t in enumerate(tiles) if all(k not in
                 [c for card in hand for c in card] for k in t)]
        return tiles.pop(rng.choice(fresh) if fresh else rng.randrange(len(tiles)))

    hand, cpu = [], []
    while len(hand) < HAND and tiles:
        hand.append(draw(hand))
    while len(cpu) < HAND and tiles:
        cpu.append(draw(cpu))

    swaps, wordless = SWAPS, 0
    st = {"words": 0, "dead": 0, "turns": 0, "out": 0, "stall": 0}
    for _ in range(400):
        st["turns"] += 1
        moves = [(i, k) for i, card in enumerate(hand)
                 if (k := playable(words, table, card))]
        solo = [] if solo_words is None else             [(i, c) for i, card in enumerate(hand) for c in card if c in solo_words]
        if moves or solo:
            if moves:
                i, k = rng.choice(moves)   # a compound outscores a solo word
            else:
                i, k = rng.choice(solo)    # the on-ramp: play the kanji AS a word
                st["solo"] = st.get("solo", 0) + 1
            hand.pop(i)
            table = k
            st["words"] += 1
            wordless = 0
            t = draw(hand)
            if t:
                hand.append(t)
            if not hand:
                st["out"] = 1
                return st
        else:
            st["dead"] += 1
            wordless += 1
            if swaps > 0 and tiles:
                swaps -= 1
                worst = 0
                for _try in range(max(1, len(tiles))):
                    tiles.append(hand[worst])
                    hand[worst] = tiles.pop(rng.randrange(len(tiles)))
                    if any(playable(words, table, c) for c in hand):
                        break
        if wordless >= STALL:
            st["stall"] = 1
            return st
        if not solitaire:
            cm = [(i, k) for i, card in enumerate(cpu)
                  if (k := playable(words, table, card))]
            if cm:
                narrow = min(degree(right, left, k) for _, k in cm)
                top = [m for m in cm if degree(right, left, m[1]) == narrow]
                i, k = rng.choice(top)
                cpu.pop(i)
                table = k
                wordless = 0
                t = draw(cpu)
                if t:
                    cpu.append(t)
                if not cpu:
                    return st
            else:
                wordless += 1
            if wordless >= STALL:
                st["stall"] = 1
                return st
    st["stall"] = 1
    return st


def run(label, words, right, left, allowed, two_sided, solitaire, n=250, solo_words=None):
    rng = random.Random(20260827)
    rows = [r for r in (match(words, right, left, rng, allowed, two_sided, solitaire, solo_words)
                        for _ in range(n)) if r]
    if not rows:
        print(f"{label:<34} no deals possible")
        return
    m = len(rows)
    turns = sum(r["turns"] for r in rows)
    print(f"{label:<34} dead {100*sum(r['dead'] for r in rows)/turns:5.1f}%   "
          f"words {sum(r['words'] for r in rows)/m:5.1f}   "
          f"went out {100*sum(r['out'] for r in rows)/m:5.1f}%   "
          f"stalled {100*sum(r['stall'] for r in rows)/m:5.1f}%"
          + (f"   solo plays {sum(r.get('solo',0) for r in rows)/m:4.1f}/match" if solo_words else ""))


def main():
    words, right, left, solo = load()
    print(f"graph {len(words)} compounds; {len(solo)} single-kanji N5/N4 words\n")
    print(f"{'variant':<34} {'dead turns':>10}   {'words':>9}   {'went out':>13}   {'stalled':>11}")
    run("baseline (shipped)", words, right, left, None, False, False)
    run("two-sided tiles", words, right, left, None, True, False)
    run("solitaire", words, right, left, None, False, True)
    run("two-sided + solitaire", words, right, left, None, True, True)
    run("beginner deck only", words, right, left, solo, False, False)
    run("beginner + two-sided (vs CPU)", words, right, left, solo, True, False)
    run("beginner + two-sided + solitaire", words, right, left, solo, True, True)
    run("solo-plays on-ramp (vs CPU)", words, right, left, None, False, False, solo_words=solo)
    run("solo-plays + two-sided (vs CPU)", words, right, left, None, True, False, solo_words=solo)
    run("solo + two-sided + solitaire", words, right, left, None, True, True, solo_words=solo)
    # Does a bigger world restore the beginner deck's density?
    global WORLD
    WORLD = 60
    print()
    print("with a 60-kanji world:")
    run("beginner + two-sided (vs CPU)", words, right, left, solo, True, False)
    run("two-sided (full deck, vs CPU)", words, right, left, None, True, False)


main()
