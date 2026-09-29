# The grammar corpus (spec 030)

What the grammar engine claims to cover, as facts with citations, in a form
the tests read. The corpus files come with spec 030; this file records the
cross-checks that run against the engine and their last results.

## Yomitan's cases, as a cross-check

[Yomitan](https://github.com/yomidevs/yomitan) tests its Japanese
deinflection rules with a hand-written list of about 1,400 cases (a headword,
an inflected surface, its class, the expected chain), in groups by verb
class. Its rules are built the way ours are, so the list is a check on our
engine. It is GPL-3.0 and KaiwaLens is MIT, so the list is **fetched, never
committed**: `tests/data/grammar/third_party/` is ignored.

Procedure:

    python tools/fetch_yomitan_cases.py
    build/bin/kaiwa_cli --script tests/lua/test_yomitan_cases.lua

The script pins the commit it fetches (`COMMIT` in it). The test deinflects
every valid case's surface and counts the ones that reach their headword in
a class we name; it holds that count at `PASSED_AT_LEAST` in the test, so a
rule change that loses a case fails, and one that gains cases raises the
floor deliberately. Yomitan's reason names are not compared: the two tables
name things differently. Cases in classes we do not have (`vz`, the ～ずる
verbs) are counted apart. Their invalid cases (forms that must not resolve)
are reported, not asserted: without a dictionary our engine over-generates by
design. The failures of the last run are written beside the fetched file,
`failures.txt`, as the backlog.

Rewriting these cases as our own list, in the corpus's own format and
with the book's citations, is a spec 030 task; until then the list is used
as it is.

Recorded results:

| Date | Yomitan commit | Valid cases in our classes | Passed | Rate |
|---|---|---:|---:|---:|
| 2026-09-29 | 77e20042 | 1257 (of 1330 fetched; 73 are ～ずる verbs) | 727 | 57.8% |

The first run's failures, by group: the irregular verbs lose most (257 of
363: the する and 来る paradigms, many in kanji spellings and honorific
forms), then the ～え slang forms (28 of 45), the historical kana spellings
(23 of 23, not a target), the honorific ～ます verbs (9 of 9), the ～ん
slang (6 of 6) and ～ないでいる (2 of 2); the plain verb classes pass about
three in four each, and their failures cluster on the same few chains. The
per-chain breakdown is `failures.txt` after a run.
