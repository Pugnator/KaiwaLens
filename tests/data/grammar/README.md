# The grammar corpus (spec 030)

What the grammar engine claims to cover, as facts with citations, in a form
the tests read. One Lua file per source book holds its inflection families
and sentence patterns (`contracts/corpus-format.md` in the spec has the
shape); `tests/lua/test_grammar_corpus.lua` and
`tests/cpp/grammar/tst_grammar_corpus.cc` run every example through the
engine and hold each entry's recorded coverage status;
`tools/grammar_corpus.py` renders, reads and parses the books' own indexes
into candidates a person confirms. This file names the sources and records
the cross-checks that run against the engine and their last results.

## Sources

The books are the owner's, in `docs/`, and never enter the repository: the
ignore rules keep `*.djvu` and `*.pdf` out, and no passage, example
sentence or page image of theirs is written anywhere here. A corpus entry
holds a headword, its forms and classes, a page (and § or entry number),
our own example forms, and a formation rule or meaning in our own words of
one sentence at most.

| Id | Book | Kind | Scan page = printed page + | Its own inventory |
|---|---|---|---:|---|
| `lavrentiev` | Б. П. Лаврентьев, *Практическая грамматика японского языка*, 3-е изд., испр., Живой язык, Москва 2002, 352 pp. | DjVu scan, Russian, no text layer | 1 | index of forms and function words pp. 341–346; contents §1–§159 pp. 347–352 |
| `kaiser` | Stefan Kaiser, Yasuko Ichikawa, Noriko Kobayashi, Hilofumi Yamamoto, *Japanese: A Comprehensive Grammar*, 2nd ed., Routledge 2013, 729 pp. | PDF with text layer | 29 | numbered contents (1.1.1 … 28.4.3); index pp. 683–698 |
| `makino_tsutsui` | Seiichi Makino, Michio Tsutsui, *A Dictionary of Advanced Japanese Grammar*, The Japan Times 2008, 849 pp. | PDF with text layer | 54 | main entries pp. 1–758; Japanese index pp. 772–792 |
| `iori` | 庵功雄, 高梨信乃, 中西久実子, 山田敏弘 (白川博之 監修), *中上級を教える人のための日本語文法ハンドブック*, スリーエーネットワーク 2001, 626 pp. | PDF scan, Japanese, no text layer | 25 | subject index (事項索引) pp. 575–601 |
| `jamashii` | グループ・ジャマシイ, *日本語文型辞典 改訂版*, くろしお出版 2023, 666 pp. | PDF scan, Japanese, no text layer | 12 (body) | numbered index (50音順索引) appended after the book, scan pages 621–666, its own "Page 1–46" |

Offsets were measured 2026-09-29 on each book's index or a numbered body
page (`lavrentiev`: scan 342 is printed 341; `kaiser`: every footer over
600 pages; `makino_tsutsui`: every footer over 770 pages; `iori`: scan 600
is printed 575; `jamashii`: scan 30 is printed 18). Citations use printed
pages; `scan_offset` in each file's `source` header turns one into the other.

The first slice is `lavrentiev`'s morphology (§36–§97: adjectives, verbs,
the connective forms, aspect, mood, the directive, the voices), the
families the rule table and the form generators must cover. The pattern
slice (`jamashii`'s index, `makino_tsutsui`'s entries, `kaiser`'s sections,
`iori`'s terms) is measured against the pattern catalogue.

Everything the tool renders or reads lives under `third_party/cache/`,
ignored; the test halves write their results under `third_party/results/`,
ignored too.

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

The corpus's own case list, `cases.lua`, is generated from the families
(`tools/grammar_corpus.py cases`, research R11) and run by
`test_deinflect.lua`; the fetched list stays as the cross-check only.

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
