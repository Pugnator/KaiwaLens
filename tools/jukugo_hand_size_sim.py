# -*- coding: utf-8 -*-
"""Jukugo Dominoes hand-size Monte Carlo (design question: why 4, not 3 or 5?).

Mirrors kotoba_jukugo's deal (start degree 3-12, BFS region <=40, guaranteed
openers, playability certificate with 24 redeal attempts) plus the PROPOSED
exchange mechanic: hand is fixed-size, "draw" returns a chosen card to the
pool and takes a random replacement; the pool recycles and mixes connected
cards with strays ("good pairs and dull ones").

Broken is defined before running:
  dead-turn rate  >= 15%   (nothing to play, must exchange)
  forced rate     >= 35%   (exactly one legal move: no decision)
  median breadth  outside 2..3 legal moves per turn
  player turns    outside 8..16 (the 3-5 minute match)
  stall endings   >= 10%   (wordless-turn guard fired)
"""
import random
import sqlite3
import statistics
from collections import defaultdict

DB = r"e:/Dropbox/Dev/IBM-PC/Win32/KaiwaLens/build/kotoba_corpus.db3"
MATCHES = 600
POOL_SIZE = 20
STALL_LIMIT = 8  # consecutive wordless turns before a score end


def iskanji(c):
    return 0x3400 <= ord(c) <= 0x9FFF or 0xF900 <= ord(c) <= 0xFAFF


def load_graph():
    db = sqlite3.connect(DB)
    right = defaultdict(list)  # a -> [b]
    left = defaultdict(list)   # b -> [a]
    words = {}
    for level, w in db.execute("SELECT level, word FROM JLPT WHERE LENGTH(word)=2"):
        if not all(iskanji(c) for c in w) or w[0] == w[1]:
            continue
        key = (w[0], w[1])
        if key in words:
            continue
        words[key] = level
        right[w[0]].append(w[1])
        left[w[1]].append(w[0])
    return words, right, left


def degree(right, left, k):
    return len(right.get(k, ())) + len(left.get(k, ()))


def longest_chain(words, table, hand):
    n = len(hand)
    memo = {}

    def best(tbl, used):
        key = (tbl, used)
        if key in memo:
            return memo[key]
        top = 0
        for i in range(n):
            if used & (1 << i):
                continue
            c = hand[i]
            if (c, tbl) in words or (tbl, c) in words:
                top = max(top, 1 + best(c, used | (1 << i)))
        memo[key] = top
        return top

    return best(table, 0)


def deal_once(words, right, left, rng, hand_n):
    starts = [k for k in right if 3 <= degree(right, left, k) <= 12]
    if not starts:
        return None
    table = rng.choice(starts)
    region, seen, frontier = [], {table}, [table]
    while frontier and len(region) < 40:
        nxt = []
        for k in frontier:
            for n2 in list(right.get(k, [])) + list(left.get(k, [])):
                if n2 not in seen:
                    seen.add(n2)
                    region.append(n2)
                    nxt.append(n2)
        frontier = nxt
    if len(region) < 8:
        return None
    openers = list(right.get(table, [])) + list(left.get(table, []))
    openers = [o for o in openers if o in seen]
    rng.shuffle(openers)
    hand = openers[:2]
    cpu = openers[2:3]
    rest = [k for k in region if k not in hand and k not in cpu]
    rng.shuffle(rest)
    # Strays pad the world when the region is thin - the dull cards.
    all_kanji = list(right.keys())
    while len(rest) < (hand_n * 2 + POOL_SIZE):
        s = rng.choice(all_kanji)
        if s != table and s not in hand and s not in cpu and s not in rest:
            rest.append(s)
    while len(hand) < hand_n:
        hand.append(rest.pop())
    while len(cpu) < hand_n:
        cpu.append(rest.pop())
    pool = rest[:POOL_SIZE]
    return table, hand, cpu, pool


def deal(words, right, left, rng, hand_n):
    best = None
    for _ in range(24):
        d = deal_once(words, right, left, rng, hand_n)
        if d is None:
            continue
        table, hand, cpu, pool = d
        mine = longest_chain(words, table, hand)
        theirs = longest_chain(words, table, cpu)
        if mine == hand_n and theirs >= min(4, hand_n):
            return d
        q = mine * 2 + min(theirs, 5)
        if best is None or q > best[0]:
            best = (q, d)
    return best[1] if best else None


def legal_moves(words, table, hand):
    out = []
    for i, c in enumerate(hand):
        if (c, table) in words:
            out.append((i, c, table))
        if (table, c) in words:
            out.append((i, table, c))
    return out


def exchange(rng, right, left, hand, pool, connected_pool):
    """Return the least connected card, take a RANDOM pool card back."""
    worst = min(range(len(hand)), key=lambda i: degree(right, left, hand[i]))
    returned = hand[worst]
    if pool:
        hand[worst] = pool.pop(rng.randrange(len(pool)))
    pool.append(returned)


def deal_world(words, right, left, rng, hand_n, world_n, hub=False):
    """One SMALL DENSE shared world: hands and pool all from ~world_n kanji
    grown greedily for INTERNAL edge density around the start. Dominoes
    works because the universe is tiny and complete; this is the kanji
    version of that."""
    starts = ([k for k in right if degree(right, left, k) >= 10] if hub
              else [k for k in right if 4 <= degree(right, left, k) <= 14])
    if not starts:
        return None
    start = rng.choice(starts)
    world = {start}
    for _ in range(world_n - 1):
        candidates = {}
        for k in world:
            for n2 in list(right.get(k, [])) + list(left.get(k, [])):
                if n2 in world:
                    continue
                internal = sum(1 for w in world
                               if (n2, w) in words or (w, n2) in words)
                candidates[n2] = internal
        if not candidates:
            break
        best = max(candidates.values())
        pick = rng.choice([k for k, v in candidates.items() if v == best])
        world.add(pick)
    if len(world) < hand_n * 2 + 3:
        return None
    members = list(world)
    rng.shuffle(members)
    members.remove(start)
    hand = members[:hand_n]
    cpu = members[hand_n:hand_n * 2]
    pool = members[hand_n * 2:]
    # Openability still matters: retry outside.
    return start, hand, cpu, pool


def play_match(words, right, left, rng, hand_n, variant):
    """variant: 'base' | 'goodpool' | 'kindcpu' | 'both'
    goodpool: the pool is refilled from kanji CONNECTED to the region
              (good pairs) with only 25% strays (dull ones).
    kindcpu:  Tanuki plays the word leaving the highest-degree table -
              it never strands the player on a dead kanji on purpose."""
    if variant.startswith("world"):
        hub = "H" in variant[5:]; tail = variant[5:].lstrip("HD"); world_n = int(tail) if tail else 16
        d = None
        for _ in range(24):
            cand = deal_world(words, right, left, rng, hand_n, world_n, hub)
            if cand is None:
                continue
            table, hand, cpu, pool = cand
            if longest_chain(words, table, list(hand)) >= min(hand_n, 3) and \
               legal_moves(words, table, list(cpu)):
                d = cand
                break
            if d is None:
                d = cand
    else:
        d = deal(words, right, left, rng, hand_n)
    if d is None:
        return None
    table, hand, cpu, pool = d
    hand, cpu, pool = list(hand), list(cpu), list(pool)
    if variant in ("goodpool", "both"):
        # Rebuild the pool: 75% neighbours of current world, 25% strays.
        world = set(hand + cpu + [table])
        good = []
        for k in world:
            for n2 in list(right.get(k, [])) + list(left.get(k, [])):
                if n2 not in world and n2 not in good:
                    good.append(n2)
        rng.shuffle(good)
        strays = [k for k in pool if k not in good]
        pool = good[: int(POOL_SIZE * 0.75)] + strays[: POOL_SIZE - int(POOL_SIZE * 0.75)]
    stats = {"breadth": [], "dead": 0, "forced": 0, "turns": 0,
             "exchanges": 0, "stall_end": 0, "won": 0}
    wordless = 0
    for _turn in range(300):
        moves = legal_moves(words, table, hand)
        stats["turns"] += 1
        stats["breadth"].append(len(moves))
        if not moves:
            stats["dead"] += 1
            wordless += 1
            if variant.endswith("D") or "D" in variant[:6]:
                # Classic draw-until-playable, bounded by the pool cycle.
                for _ in range(len(hand) + 3):
                    exchange(rng, right, left, hand, pool, None)
                    stats["exchanges"] += 1
                    if legal_moves(words, table, hand):
                        break
            else:
                exchange(rng, right, left, hand, pool, None)
                stats["exchanges"] += 1
        else:
            if len(moves) == 1:
                stats["forced"] += 1
            i, a, b = rng.choice(moves)
            table = hand.pop(i)
            wordless = 0
            if not hand:
                stats["won"] = 1
                return stats
        if wordless >= STALL_LIMIT:
            stats["stall_end"] = 1
            return stats
        cmoves = legal_moves(words, table, cpu)
        if cmoves:
            if variant in ("kindcpu", "both"):
                # Leave the friendliest table: highest degree wins.
                best_deg = max(degree(right, left, cpu[m[0]]) for m in cmoves)
                top = [m for m in cmoves if degree(right, left, cpu[m[0]]) == best_deg]
            else:
                lvl = max(words[(m[1], m[2])] for m in cmoves)
                top = [m for m in cmoves if words[(m[1], m[2])] == lvl]
            i, a, b = rng.choice(top)
            table = cpu.pop(i)
            wordless = 0
            if not cpu:
                return stats
        else:
            exchange(rng, right, left, cpu, pool, None)
            wordless += 1
        if wordless >= STALL_LIMIT:
            stats["stall_end"] = 1
            return stats
    stats["stall_end"] = 1
    return stats


def main():
    words, right, left = load_graph()
    print(f"graph: {len(words)} words, {len(set(list(right) + list(left)))} kanji")
    print(f"{'N':>2} {'deals%':>7} {'breadth médian/mean':>20} {'dead%':>6} {'forced%':>8} "
          f"{'turns med':>9} {'exch/match':>10} {'stall%':>7} {'win%':>5}")
    import sys
    variant = sys.argv[1] if len(sys.argv) > 1 else "base"
    print("variant:", variant)
    for hand_n in (3, 4, 5, 6, 7):
        rng = random.Random(42)
        runs = []
        fails = 0
        for _ in range(MATCHES):
            s = play_match(words, right, left, rng, hand_n, variant)
            if s is None:
                fails += 1
            else:
                runs.append(s)
        if not runs:
            print(f"{hand_n:>2}  infeasible (world too small)")
            continue
        breadth = [b for s in runs for b in s["breadth"]]
        dead = sum(s["dead"] for s in runs) / max(1, sum(s["turns"] for s in runs))
        forced = sum(s["forced"] for s in runs) / max(1, sum(s["turns"] for s in runs))
        turns = statistics.median(s["turns"] for s in runs)
        exch = statistics.mean(s["exchanges"] for s in runs)
        stall = statistics.mean(s["stall_end"] for s in runs)
        won = statistics.mean(s["won"] for s in runs)
        print(f"{hand_n:>2} {100 * (1 - fails / MATCHES):>6.1f}% "
              f"{statistics.median(breadth):>9.1f}/{statistics.mean(breadth):>8.2f} "
              f"{100 * dead:>5.1f}% {100 * forced:>7.1f}% {turns:>9.1f} {exch:>10.2f} "
              f"{100 * stall:>6.1f}% {100 * won:>4.0f}%")


main()
