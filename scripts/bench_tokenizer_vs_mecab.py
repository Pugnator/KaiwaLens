#!/usr/bin/env python3
"""Score MeCab against our tokenizer on the golden corpus (issue #317).

#317 says the choice should be decided on data from the harness that produced
the 0.922 figure, not on opinion. This runs MeCab over the *same* sentences in
tests/cpp/tokenizer/tst_tokenizer_corpus.cc, with the *same* metric, so the two
numbers can be put in one table honestly.

The metric is a reimplementation of `boundaries()` in that test: a token list
implies a set of internal boundary positions measured in codepoints, and the
score is micro-averaged precision/recall/F1 over those sets. Reimplemented
rather than shared because the test is C++ and this has to shell out to MeCab.

Usage:
    python scripts/bench_tokenizer_vs_mecab.py [--mecab PATH] [--dic DIR]...

Ours is not run here — get it from the test itself, which prints a line per
option profile:

    ./build/bin/cpp_tests --gtest_filter=TokenizerCorpusTest.*

What this does NOT measure: latency, memory, or startup. It spawns one MeCab
process per sentence, so its timings are process-spawn noise. Those costs are
listed as risks on #317 and are still open.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import subprocess
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
CORPUS_SOURCE = REPO_ROOT / "tests" / "cpp" / "tokenizer" / "tst_tokenizer_corpus.cc"

# Dictionaries worth comparing. naist-jdic and UniDic are both scored so that
# "MeCab is better" can be told apart from "UniDic is better" — if only the
# dictionary mattered, our own UniDic re-check would already have closed the
# gap.
DEFAULT_DICS = [
    ("naist-jdic", "C:/msys64/ucrt64/lib/mecab/dic/naist-jdic"),
    ("unidic-lite", "C:/Users/Pugnator/AppData/Roaming/Python/Python312/site-packages/unidic_lite/dicdir"),
]


def load_corpus(path: pathlib.Path) -> list[dict]:
    """Parse kCorpus out of the C++ test so the two never drift apart."""
    text = path.read_text(encoding="utf-8")
    try:
        block = text.split("const std::vector<CorpusSentence> kCorpus = {", 1)[1].split("\n};", 1)[0]
    except IndexError:
        sys.exit(f"could not find kCorpus in {path} — has the test been restructured?")

    string = r'"([^"]*)"'
    rows = []
    for match in re.finditer(r"\{\s*" + string + r"\s*,\s*\{(.*?)\}\s*\}", block, re.S):
        rows.append({"text": match.group(1), "gold": re.findall(string, match.group(2))})
    return rows


def boundaries(tokens: list[str]) -> set[int]:
    """Internal boundary offsets in codepoints, as tst_tokenizer_corpus.cc does."""
    out: set[int] = set()
    position = 0
    for token in tokens[:-1]:
        position += len(token)
        out.add(position)
    return out


def mecab_tokens(mecab: str, dicdir: str, text: str) -> list[str]:
    result = subprocess.run(
        [mecab, "-d", dicdir, "-O", "wakati"],
        input=text + "\n",
        capture_output=True,
        text=True,
        encoding="utf-8",
    )
    if result.returncode != 0:
        raise RuntimeError((result.stderr or "").strip()[:300])
    return result.stdout.strip().split()


def score(name: str, mecab: str, dicdir: str, rows: list[dict], show: int) -> None:
    if not pathlib.Path(dicdir).is_dir():
        print(f"{name:<16} SKIPPED — no dictionary at {dicdir}")
        return

    true_positive = predicted = expected = exact = 0
    disagreements = []

    for row in rows:
        try:
            got = mecab_tokens(mecab, dicdir, row["text"])
        except (RuntimeError, FileNotFoundError) as exc:
            print(f"{name:<16} FAILED — {exc}")
            return

        got_set, gold_set = boundaries(got), boundaries(row["gold"])
        true_positive += len(got_set & gold_set)
        predicted += len(got_set)
        expected += len(gold_set)
        if got == row["gold"]:
            exact += 1
        else:
            disagreements.append((row["text"], "|".join(row["gold"]), "|".join(got)))

    precision = true_positive / predicted if predicted else 0.0
    recall = true_positive / expected if expected else 0.0
    f1 = 2 * precision * recall / (precision + recall) if (precision + recall) else 0.0

    print(f"{name:<16} F1={f1:.3f}  P={precision:.3f}  R={recall:.3f}  exact={exact}/{len(rows)}")

    for text, gold, got in disagreements[:show]:
        print(f"    {text}\n      gold: {gold}\n      got : {got}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--mecab", default="mecab", help="mecab executable (default: from PATH)")
    parser.add_argument(
        "--dic",
        action="append",
        metavar="NAME=DIR",
        help="dictionary to score; repeatable. Overrides the built-in list.",
    )
    parser.add_argument("--show", type=int, default=4, help="disagreements to print per dictionary")
    parser.add_argument("--json", action="store_true", help="dump the parsed corpus and exit")
    args = parser.parse_args()

    rows = load_corpus(CORPUS_SOURCE)
    if args.json:
        print(json.dumps(rows, ensure_ascii=False, indent=2))
        return

    dictionaries = DEFAULT_DICS
    if args.dic:
        dictionaries = []
        for entry in args.dic:
            name, _, directory = entry.partition("=")
            dictionaries.append((name, directory or name))

    print(f"corpus: {len(rows)} sentences from {CORPUS_SOURCE.relative_to(REPO_ROOT)}")
    print("metric: micro-averaged internal boundary F1 (codepoint offsets)\n")
    for name, directory in dictionaries:
        score(name, args.mecab, directory, rows, args.show)

    print("\nOurs: run the test itself —")
    print("  ./build/bin/cpp_tests --gtest_filter=TokenizerCorpusTest.*")


if __name__ == "__main__":
    main()
