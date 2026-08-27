# -*- coding: utf-8 -*-
"""Jukugo Dominoes reward-economy Monte Carlo (D21).

Answers the questions Phase A of specs/016-jukugo-dominoes must answer
before any reward is priced:

  1. How often is a match WON?  That is the grant rate: rewards are earned
     by winning, so the win rate sets how fast a session wallet fills.
  2. How often does a player reach a dead hand and BREAK a card?  That is
     how often a Scholar Vision perk could matter.
  3. What does Scholar Vision change?  A correct cut keeps the radical; a
     blind crack keeps a random part.  Different card, different chain.

WHY A NEW FILE and not an extension of jukugo_hand_size_sim.py: that one
mirrors the PRE-D16 rules (spend-only hand, no refill, single-copy deck,
commonness CPU).  Measuring today's questions in yesterday's structure is
the mistake the constitution names in Principle I - a measured number is
only as good as the structure it was measured in.  This file mirrors the
CURRENT rules: dense world, multiset deck, hand of 5 with refill, limited
swaps, the cruel CPU, going-out burden and score-decides endings.

WHAT THIS CANNOT MEASURE, stated plainly: the value of a HINT.  A hint
reveals a legal move, and the simulated player already enumerates every
legal move - it is omniscient where a human is not.  A simulator can price
what changes the RULES; it cannot price what changes the player's
knowledge.  The hint's score cost is measurable here; its cognitive
benefit must come from playtest, and stays marked [H].

Usage:  python tools/jukugo_reward_sim.py [--matches N] [--db PATH]
"""
import argparse
import os
import random
import sqlite3
from collections import defaultdict

# Rules mirrored from kotoba_jukugo.hpp (keep in sync when they change).
HAND_SIZE = 5
WORLD_SIZE = 36
DECK_COPIES = 3
PARTNERS_PER_COPY = 3
SWAPS = 3          # Match::kAir - "swaps" on screen
STALL_LIMIT = 8


def iskanji(c):
    return 0x3400 <= ord(c) <= 0x9FFF or 0xF900 <= ord(c) <= 0xFAFF


def default_db():
    for path in (os.path.expandvars(r"%APPDATA%\KotobaBattle\db\corpus.db3"),
                 r"build/kotoba_corpus.db3",
                 os.path.expandvars(r"%APPDATA%\KaiwaLens\db\corpus.db3")):
        if os.path.exists(path):
            return path
    raise SystemExit("No corpus found; pass --db")


def load_graph(db_path):
    """The compound graph plus each kanji's radical parts, from the corpus."""
    db = sqlite3.connect(db_path)
    right, left, words = defaultdict(list), defaultdict(list), {}
    for level, w in db.execute("SELECT level, word FROM JLPT WHERE LENGTH(word)=2"):
        if not all(iskanji(c) for c in w) or w[0] == w[1]:
            continue
        key = (w[0], w[1])
        if key in words:
            continue
        words[key] = level
        right[w[0]].append(w[1])
        left[w[1]].append(w[0])

    # Radical answers and immediate parts, the same sources Cut and Crack
    # read: a marked group whose element is itself a kanji.
    radical, parts = {}, defaultdict(list)
    for gid, element, rad in db.execute(
            "SELECT groupID, element, radical FROM KanjiVG_group "
            "WHERE element != '' AND groupID NOT LIKE '%-%'"):
        try:
            ch = chr(int(gid, 16))
        except ValueError:
            continue
        if len(element) != 1 or not iskanji(element) or element == ch:
            continue
        if element not in parts[ch]:
            parts[ch].append(element)
        if rad:
            radical[ch] = element
    return words, right, left, radical, parts


def degree(right, left, k):
    return len(right.get(k, ())) + len(left.get(k, ()))


def legal_moves(words, table, hand):
    out = []
    for i, c in enumerate(hand):
        if (c, table) in words:
            out.append((i, c, table))
        if (table, c) in words:
            out.append((i, table, c))
    return out


def longest_chain(words, table, hand):
    best = 0
    def walk(cur, remaining, n):
        nonlocal best
        best = max(best, n)
        for i, c in enumerate(remaining):
            if (c, cur) in words or (cur, c) in words:
                walk(c, remaining[:i] + remaining[i + 1:], n + 1)
    walk(table, list(hand), 0)
    return best


def deal_world(words, right, left, rng):
    """The dense world + multiset deck of D16."""
    starts = [k for k in right if 4 <= degree(right, left, k) <= 14]
    if not starts:
        return None
    table = rng.choice(starts)
    world = {table}
    while len(world) < WORLD_SIZE:
        best, best_score = [], 0
        for k in world:
            for n in list(right.get(k, ())) + list(left.get(k, ())):
                if n in world:
                    continue
                score = sum(((n, w) in words) + ((w, n) in words) for w in world)
                if score > best_score:
                    best_score, best = score, [n]
                elif score == best_score:
                    best.append(n)
        if not best:
            break
        world.add(rng.choice(best))
    if len(world) < HAND_SIZE * 2 + 3:
        return None

    deck = []
    for k in world:
        partners = sum(1 for w in world if (k, w) in words or (w, k) in words)
        copies = 1 + min(DECK_COPIES - 1, partners // PARTNERS_PER_COPY)
        deck.extend([k] * copies)
    rng.shuffle(deck)

    def draw_avoiding(hand):
        fresh = [i for i, c in enumerate(deck) if c not in hand]
        at = rng.choice(fresh) if fresh else rng.randrange(len(deck))
        return deck.pop(at)

    hand, cpu = [], []
    while len(hand) < HAND_SIZE and deck:
        hand.append(draw_avoiding(hand))
    while len(cpu) < HAND_SIZE and deck:
        cpu.append(draw_avoiding(cpu))
    return table, hand, cpu, deck


def deal(words, right, left, rng):
    """24 attempts at a certified deal, best-effort fallback (D16)."""
    best, best_quality = None, -1
    for _ in range(24):
        cand = deal_world(words, right, left, rng)
        if cand is None:
            continue
        table, hand, cpu, deck = cand
        mine = longest_chain(words, table, hand)
        theirs = 1 if legal_moves(words, table, cpu) else 0
        if mine >= min(3, HAND_SIZE) and theirs:
            return cand
        quality = mine * 2 + theirs
        if quality > best_quality:
            best_quality, best = quality, cand
    return best


def draw_avoiding(rng, deck, hand):
    if not deck:
        return None
    fresh = [i for i, c in enumerate(deck) if c not in hand]
    at = rng.choice(fresh) if fresh else rng.randrange(len(deck))
    return deck.pop(at)


def play_match(words, right, left, radical, parts, rng, perk, extra_swaps=0, sure_draws=0):
    """One match. perk: 'none' | 'scholar' (Cut always names the radical).

    The player breaks a card when dead and out of swaps; without the perk
    the kept part is chance (a crack, or a missed cut), with it the kept
    part is the radical.
    """
    d = deal(words, right, left, rng)
    if d is None:
        return None
    table, hand, cpu, deck = d
    swaps = SWAPS + extra_swaps
    sure = sure_draws
    stats = {"words": 0, "dead": 0, "turns": 0, "breaks": 0,
             "break_useful": 0, "won": 0, "stall": 0}
    wordless = 0

    for _ in range(300):
        stats["turns"] += 1
        moves = legal_moves(words, table, hand)
        if moves:
            i, a, b = rng.choice(moves)
            table = hand.pop(i)
            stats["words"] += 1
            wordless = 0
            card = draw_avoiding(rng, deck, hand)
            if card:
                hand.append(card)
            if not hand:
                stats["won"] = 1
                return stats
        else:
            stats["dead"] += 1
            wordless += 1
            if sure > 0:
                # A guaranteed pair: swap the worst card for one that
                # chains from the table (D10's "one dull card is replaced
                # with a possible pair") - a reward the simulator CAN
                # price, because it changes the rules, not the player.
                sure -= 1
                playable = [i for i, c in enumerate(deck)
                            if (c, table) in words or (table, c) in words]
                if playable:
                    worst = min(range(len(hand)), key=lambda j: degree(right, left, hand[j]))
                    at = rng.choice(playable)
                    deck.append(hand[worst])
                    hand[worst] = deck.pop(at)
            elif swaps > 0:
                swaps -= 1
                # Exchange: worst card out, draw until playable within a cycle.
                worst = min(range(len(hand)), key=lambda j: degree(right, left, hand[j]))
                for _try in range(max(1, len(deck))):
                    if not deck:
                        break
                    deck.append(hand[worst])
                    hand[worst] = deck.pop(rng.randrange(len(deck)))
                    if legal_moves(words, table, hand):
                        break
            else:
                # Break a card: the perk decides whether knowledge or chance
                # picks what is kept.
                breakable = [j for j, c in enumerate(hand) if parts.get(c)]
                if breakable:
                    j = rng.choice(breakable)
                    card = hand[j]
                    if perk == "scholar" and radical.get(card):
                        kept = radical[card]
                    else:
                        kept = rng.choice(parts[card])
                    hand[j] = kept
                    stats["breaks"] += 1
                    if legal_moves(words, table, hand):
                        stats["break_useful"] += 1
        if wordless >= STALL_LIMIT:
            stats["stall"] = 1
            break

        # Tanuki, cruel: narrow the board (D20).
        cmoves = legal_moves(words, table, cpu)
        if cmoves:
            narrow = min(degree(right, left, cpu[m[0]]) for m in cmoves)
            top = [m for m in cmoves if degree(right, left, cpu[m[0]]) == narrow]
            i, a, b = rng.choice(top)
            table = cpu.pop(i)
            wordless = 0
            card = draw_avoiding(rng, deck, cpu)
            if card:
                cpu.append(card)
            if not cpu:
                return stats
        else:
            wordless += 1
            worst = min(range(len(cpu)), key=lambda j: degree(right, left, cpu[j]))
            if deck:
                deck.append(cpu[worst])
                cpu[worst] = deck.pop(rng.randrange(len(deck)))
        if wordless >= STALL_LIMIT:
            stats["stall"] = 1
            break
    return stats


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--matches", type=int, default=400)
    ap.add_argument("--db", default=None)
    ap.add_argument("--seed", type=int, default=20260827)
    args = ap.parse_args()

    db_path = args.db or default_db()
    print(f"corpus: {db_path}")
    words, right, left, radical, parts = load_graph(db_path)
    print(f"graph: {len(words)} two-kanji words, {len(radical)} kanji with a radical answer, "
          f"{len(parts)} decomposable")

    variants = [
        ("baseline", dict(perk="none")),
        ("scholar vision", dict(perk="scholar")),
        ("+1 swap", dict(perk="none", extra_swaps=1)),
        ("+3 swaps", dict(perk="none", extra_swaps=3)),
        ("1 sure draw", dict(perk="none", sure_draws=1)),
        ("3 sure draws", dict(perk="none", sure_draws=3)),
    ]
    for label, kwargs in variants:
        rng = random.Random(args.seed)
        rows = [r for r in (play_match(words, right, left, radical, parts, rng, **kwargs)
                            for _ in range(args.matches)) if r]
        n = len(rows)
        won = sum(r["won"] for r in rows)
        stall = sum(r["stall"] for r in rows)
        turns = sum(r["turns"] for r in rows)
        dead = sum(r["dead"] for r in rows)
        breaks = sum(r["breaks"] for r in rows)
        useful = sum(r["break_useful"] for r in rows)
        print(f"\n{label}  ({n} matches)")
        print(f"  going-out rate   {100*won/n:5.1f}%   <- how often a match is WON outright")
        print(f"  stall endings    {100*stall/n:5.1f}%   (score decides)")
        print(f"  words / match    {sum(r['words'] for r in rows)/n:5.1f}")
        print(f"  dead turns       {100*dead/turns:5.1f}% of player turns")
        print(f"  breaks / match   {breaks/n:5.2f}")
        if breaks:
            print(f"  breaks that freed the hand  {100*useful/breaks:5.1f}%")


if __name__ == "__main__":
    main()
