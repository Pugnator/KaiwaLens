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

### The full reading, 2026-09-30

All five books were read once, whole, by `tools/grammar_corpus_ocr_night.cmd`
on the owner's PC (a first attempt on the night of 2026-09-29 stopped in
mokuro after three minutes; the rerun from 10:19 to 17:50 finished):

| Book | Reader | Pages | Median per page | Total | Index candidates | Unparsed index rows |
|---|---|---:|---:|---:|---:|---:|
| `kaiser` | pdftotext | 729 | — | 4 s | 626 | 11 |
| `makino_tsutsui` | pdftotext | 849 | — | 6 s | 1,477 | 4 |
| `jamashii` | mokuro columns; Tesseract rows for the index | 666 | 20.0 s | 3 h 46 min | 2,290 | 44 |
| `iori` | mokuro columns; Tesseract rows for the index | 626 | 11.9 s | 2 h 4 min | 685 | 174 |
| `lavrentiev` | mokuro columns (rendered in the container) | 353 | 28.9 s | 1 h 42 min | 329 | 426 |

The cache is 2.1 GB. The unparsed rows are listed in each book's
`unparsed.txt`; `lavrentiev`'s are mostly the noisy Cyrillic index (as on
2026-09-29), `iori`'s the subject index's multi-line entries.

## The coverage tests and the recorded statuses

Two halves run every example of every entry through the engine and compare
the result with the `coverage` recorded in the entry:

    build/bin/kaiwa_cli script tests/lua/test_grammar_corpus.lua     # chain, stemmer, finder
    build/bin/cpp_tests --gtest_filter=GrammarCorpus.*                  # analyzer, card (from build/bin)

A recorded path that stops resolving is a `REGRESSION` and fails the test,
naming the entry, its page and §, the example and the path; a path that
starts resolving is printed as `RAISE`. `py -3 tools/grammar_corpus.py
record <source>` runs both halves and rewrites the recorded statuses for a
person to commit; `report` prints them with the not-covered entries in the
book's order (the backlog). Measured 2026-09-29 on the S1 slice (59 families, 10 patterns, 520
generated cases): the Lua half 0.5 s, the C++ half 10 s (its cost is the
card, which looks each example up as the application does); under the 30 s
of research R12 together. `ctest -N -L corpus` lists `lua_grammar_corpus`;
`tools/release_check.py --run-tests` runs every suite in `tests/lua/suites.txt`,
so the version gate picks both halves up.

First statuses, `lavrentiev` §36–§97, recorded 2026-09-29: families 17
covered, 23 partial, 19 none (of 59); patterns 9 covered, 1 none (of 10).
The gaps clustered: the 来る paradigm written in kanji had rules only in
kana; ないで, ても, だろう/でしょう, てほしい, つつ(ある), てみせる, たがる
and the うる potential had none; する's stems (し, せずに, せん, するまい,
愛せる) were missing; the short causative could not follow a passive
(待たされる); the stemmer answered a fabricated base when nothing validated
(赤い → 赤いる), and one answer flipped between runs (来ませんでした →
来る or 来ませんでしる: the fallback took the first entry of a list built
in `pairs()` order).

Second recording, the same day, after those went into the rule table and the
stemmer: families **30 covered, 29 partial, 0 none**; patterns 10 covered
(なくてはなりません joined the obligation catalogue). Every family reaches
its lemma through the rule chains; what stays partial is the stemmer, the
analyzer or the card preferring a headword the dictionary has for the
surface itself - 読める, 打たれる, 持っていく, 飛び出す, 食べはじめる,
うれしがる, 待たす, できる, ありえる, and 来たる/したる for the たり forms -
or, in the C++ half, a surface that is also a non-conjugating entry (飛んだ,
曲がった, 止まれ, しろ, 話し) or a する form the card leads with another
entry for (した → 下). Those are policy, not gaps: a dictionary-first answer
against the book's grammatical one. The stemmer now settles one such
conflict by frequency: a catalog answer UniDic has never seen loses to a
chain answer it knows, and at one strip depth the more frequent wins
(来て → 来る, not 来てる; したい → する, not 慕う; 来させる → 来る, not
来す; 読め → 読む, not 読める); deeper chains still lose to a catalog word
UniDic knows.

**SC-003, checked 2026-09-29**: with `r("た", "る", {"ta"}, {"v1"})`
commented out of group `ta`, the Lua half failed with seven `REGRESSION`
lines, among them `REGRESSION  lavrentiev:past  (p. 98, §51)  example 食べた
-> 食べる [v1]  path chain: no chain reaches 食べる in class v1`; with the
rule restored, three tests green, no `RAISE`.

## Where the books disagree

`lavrentiev.lua`'s 55 cited families and 10 patterns were compared with
Kaiser's sections on 2026-09-30 (T036): 34 agree, 24 carry a `differences`
entry naming Kaiser's section, what it says and the choice made, and 8 had
cited the wrong Kaiser section, corrected. Most differences are Kaiser adding
na-adjectives and nouns (だったら, でも, だったり, 大丈夫だろう), spoken
contractions (けりゃ, んな, なきゃ, なくちゃ, ちゃ, じゃ) or a restriction to
volitional verbs (てある, ておく, てみる). Two changed our reading of a family:
`verbal_adjective_ta`'s criterion is a stative ている, not intransitivity, and
`negative_mai` takes both 食べまい and 食べるまい, with しまい and 来まい.

The choices name the gaps they leave, as the rule table's backlog:
na-adjective がる and さ; くありません; the りゃ contractions; だったり,
だったら and だろう after na-adjectives and nouns; しまい and 来まい; くれ as
くれる's imperative; んな; the ra-less potential (食べれる); and in the
catalogue, the obligation, permission and prohibition contractions.

Taken up the same day: every gap above except the nouns (the rule table has
no noun class; だったら after a noun is the tokenizer's) went into the rule
table or the catalogue, each with an example on its family. One stays open
on the stemmer path: くれ reaches くれる through the chains, but the stemmer
prefers 繰る (くる, whose surface UniDic counts with 来る's); its example
names the chain, analyzer and card paths only. And one on the analyzer
path: JMdict lists すんな as an expression of its own ("contraction of
するな"), and the analyzer lets a surface's own entry win (#290), so it
answers すんな, not する; its example names the chain, stemmer and card
paths, and 見んな holds the analyzer path. Leading with the book's lemma
when a headword is also an inflection is T045.

## By the book (T045)

Since 2026-10-01 a headword that the books read as a form of another word
leads with that word, in the stemmer, the analyzer and the card, with the
headword second: 読める is 読む's, 打たれる 打つ's, しろ and した する's,
いただきます いただく's. UniDic decides which headwords those are, because
JMdict cannot (it cross-references 取れる to 取る and 読める to nothing):
UniDic files 読める under 読む alone and 開ける under 開ける before 開く.
Where it has the surface only as itself (生まれる, 改めて, 決して) the surface
stays, and where it takes the surface apart its first piece decides (食べ|
られる is 食べる's, に|つい|て is not につく's). A bare masu stem never
counts, so は, で and 話 stay what they are; the cases are in
`tests/lua/test_lemma_corpus.lua`.

It moved seven families to covered (30 to 37) and lost no path. Three of
its own cases stay headwords: すんな and 飛んだ, which UniDic takes apart
wrongly (す|ん|な, 飛|ん|だ), and くれ, whose only chain to くれる is the bare
stem. The 22 still partial are mostly the analyzer's own ranking on kana
homographs (あつく as 厚い, 帰ろう as 返る), the short causatives JMdict and
UniDic both list as verbs (待たす), and the continuative stems the guard
excludes on purpose.

### The 22 partial families, by cause (spec 032 T025, 2026-10-01)

Recorded after PRs #403 and #404: 37 covered, 22 partial. A family is
partial when one of its examples fails one path; the path and what it
answered are in `third_party/results/cpp-half.log` and `lua-half.log`.
The corpus asks the analyzer about each surface alone, with no sentence
around it, so a fix has to be right for the bare word.

| Cause | Family: example -> what the path answered | Path |
|---|---|---|
| The surface is a dictionary word of its own, and the analyzer or the card leads with it (dictionary-first, as #290 decided) | adj_stem_noun: 高さ, あつさ -> the nouns; adj_garu: うれしがる -> its own verb; verbal_adjective_ta: 曲がった -> its own adjective; negative_zu: せずに -> the expression; negative_nu: せん -> 千, 線...; conditional_ba: すれば -> the expression; aspect_compound: 飛び出した -> 飛び出す; potential: できる -> its own verb; potential_uru: ありえない -> ありえる; passive: される (card); causative: させる (card) | analyzer, card, stemmer |
| Short causatives that JMdict and UniDic both list as verbs | causative_short: 待たす, 歩かす; causative_passive: 待たされる -> 待たす, 飲まされた -> 飲ます, させられる -> させる | analyzer, card, stemmer |
| The kanji in the surface not respected | volitional: 帰ろう -> 返る | analyzer |
| A kana surface with several kanji spellings, one picked | adj_adverbial: あつく -> 厚い; adj_presumptive: あつかろう -> 厚い; volitional: つけよう -> 付く | analyzer |
| 来 read as another verb than 来る | past: 来た -> 来た; te_form: 来て -> 来てる; representative_tari: 来たり -> 来たる; conditional_tara: 来たら -> 来たる; causative: 来させる -> 来す; causative_passive: 来させられる -> 来す | analyzer, stemmer |
| UniDic takes the surface apart wrongly (T045) | past: 飛んだ; te_form: 飛んで | analyzer |
| する forms read as another word | representative_tari: したり -> したる | analyzer, stemmer |
| Continuative stems: the owner's decision (spec 030 T045) | continuative_stem: 話し, 読み, し, 来 | analyzer, card |
| The bare stem is the only chain (T045) | imperative: くれ | analyzer, card |

The first group is the dictionary-first policy working as decided, not a
fault: those surfaces are words in their own right, and the book reads
them as forms. Spec 032 works the next five groups (T026-T028); the
continuative stems wait for the owner.

**What spec 032 moved (2026-10-02): 37 -> 43 covered, 16 partial, no
REGRESSION, Yomitan 846.**

- An inflected surface UniDic knows is not the word as written: 帰ろう,
  あつく, あつかろう and 来たら had matched UniDic's inflected surface and
  taken the as-written tier. adj_adverbial, adj_presumptive, volitional and
  conditional_tara covered.
- The book's word is always weighed by the analyzer, whatever the
  stemmer's class hint (する for すれば). conditional_ba covered; ありえない's
  analyzer path passes.
- Short causatives by the book, by the rule group (待たす, 歩かす, 待たされる,
  飲まされた). causative_short covered.

**What is left, by cause.** Besides the dictionary-first group and the
owner's continuative stems:

- *The UniDic lattice takes kanji-and-kana verbs apart.* The in-house
  lattice (`Morph.analyze`) reads 来た as 来[ライ] + た, 飛んだ as 飛[ヒ] +
  ん + だ, 曲がった as 曲[キョク] + が + っ + た and 高さ as 高[コウ] + さ: a
  one-kanji noun wins because the lattice weighs word costs only, without
  MeCab's connection costs between morphemes. This one cause is under past,
  te_form, representative_tari (来たり), causative and causative_passive
  (来させる), and it feeds the book-lemma check. Giving the lattice
  connection costs is its own piece of work, not a rule here.
- *UniDic reads せずに and せん as せる* (せ + ず, せ + ん), so the book's word
  for negative_zu and negative_nu follows UniDic, not the book.
- *The lattice reads される and させる as さ + れる, さ + せる* with さ as
  its own lemma, so passive and causative keep the card's する entry.
- *The stemmer prefers ありえる* for ありえない (potential_uru's last path):
  letting it follow the book's word everywhere cost negative_zu its
  stemmer path, and was reverted.

## Spec 033: word joins

Where KaiwaLens cuts text, scored by `tests/lua/test_word_boundaries.lua` on
the 543 sentences of UD Japanese GSD's test split (fetched by
`tools/fetch_grammar_cases.py gsd ud`, never committed): the analyser
(`Morph.analyze`) against GSD's short units, the reading strip
(`Stemmer.segment`) against GSDLUW's long units. The strip's score is a floor
to hold, not a target: GSDLUW keeps compounds whole that the strip cuts
because the dictionary has the parts (spec 033 research R10).

| Date | What | Analyser F1 (GSD) | Exact | Strip F1 (GSDLUW) | Exact | Corpus |
|---|---|---:|---:|---:|---:|---|
| 2026-10-02 | before joins (T003): the floors | 95.03 | 162/543 | 82.13 | 18/543 | 43 covered, 16 partial (of 59); patterns 10 of 10 |
| 2026-10-02 | joins on (T010-T014): 1418 x 1317 groups, exact 1000 x 1000 | 98.38 | 405/543 | 82.36 | 18/543 | 48 covered, 11 partial; patterns 10 of 10; no REGRESSION |

Floors raised (T015): analyser 98.38 (98.3817), strip 82.35 (82.3560), each
the score rounded down. A floor set above its score fails the suite, naming
it (T017, checked with a copy of the suite at 99.50). Keeping 2,000 contexts
exact instead of 1,000 scores 98.39 (T016): not worth four times the block.

The strip with joins on (T019), against GSDLUW's long units: 50 of 543
sentences split differently, 26 better, 14 worse, 10 neutral; F1 82.13 to
82.36. Better: 民族派|の|みなさん (was の|みなさん cut as のみ|なさん), 品性|の|かけら
(was のか|けら), 情報|を|もと|に (was をも|とに). Worse: も|オ|ススメ (was
も|オススメ), と言われていたス|トラス|バーグ, まじめ|にやっ|て|いる (was に|やっている).
Most of the worse are katakana words the analyser has no row for: it takes
an unknown character as a one-character node, where MeCab groups a run of
unknown katakana into one; with joins weighed, that difference shows. A
cause of its own, recorded for a later spec, not changed here.

Speed (T020), the strip's splitting of the 543 sentences cut to 40
characters, five passes, one build, the corpus with and without the tables:
5.64 / 5.70 ms a line without, 5.59 / 5.38 with (two runs each): no slower
(SC-005: at most 1.2x).

What the joins moved (T014): past, passive, adj_stem_noun, adj_garu and
verbal_adjective_ta to covered. One family regressed on the way and was
mended: desiderative_tagaru, whose したがる the joined reading takes as し
(the past auxiliary き) + たがる. A word does not open with an auxiliary, so
the stemmer now asks the word-cost reading (`Morph.analyzeByWordCosts`) when
the joined one does (stemmer.lua, `unidic_reads_as`).

With joins on, the analyser (Morph) reads 来た, 来て, 来たら, 来たり, 飛んだ,
曲がった, 高さ and される as the book does, with or without MeCab's
dictionary (`test_word_joins`). The 11 still partial, by cause:

| Cause | Families: example -> what the path answered |
|---|---|
| A headword of its own leads (dictionary-first, #290) | aspect_compound: 飛び出した -> 飛び出す; potential: できる; potential_uru: ありえない -> ありえる; causative / causative_passive: させる, させられる (card, stemmer) |
| The analyzer (WordAnalyzer) prefers a headword the lattice no longer reads | representative_tari: 来たり -> 来たる; te_form: 来て -> 来てる |
| A bare word UniDic itself reads otherwise, joins or not (research R3) | causative / causative_passive: 来させる -> 来す; negative_nu: せん; negative_zu: せずに; representative_tari: したり -> したる (stemmer) |
| The owner's decision on bare stems (spec 030 T045) | continuative_stem: 話し, 読み, し, 来; imperative: くれ |

## Spec 034: the own analyser against MeCab

`tools/mecab_reference.py` scores real MeCab (fugashi, UniDic's MeCab
dictionary) on the same two texts, and `test_word_boundaries` prints it
beside the own scores. On GSDLUW the strip itself is run with MeCab
answering every question it asks its analyser. MeCab's numbers are shown,
never judged.

| Date | What | Analyser F1 (GSD) | Exact | MeCab | Strip F1 (GSDLUW) | Strip on MeCab | Corpus |
|---|---|---:|---:|---:|---:|---:|---|
| 2026-10-02 | before any change (T004), 0.70.49 | 98.38 | 405/543 | 98.88, 421/543 | 82.36 | 82.41 | 48 covered, 11 partial; patterns 10 of 10 |
| 2026-10-02 | the analysis spells its input (T007): a surface is the text it covers | 98.64 | 405/543 | 98.88, 421/543 | 82.36 | 82.41 | |

| 2026-10-02 | unknown words (T015-T018): UniDic's 11 character classes, unk.def's 35 rows, their contexts keyed and counted with the joins; the strip keeps the analyser's unknown word whole | 99.01 | 422/543 | 98.88, 421/543 | 82.58 | 82.58 (MeCab's unknown words marked as such) | |

Floor raised (T008): analyser 98.64 (98.6432); the strip's stays 82.35.
Floors raised (T018): analyser 99.00 (99.0064), strip 82.57 (82.5756). The
disputed cuts on GSD fell from 169 to 59, 45 of them the own analyser right;
unknown runs cut a character at a time, 70 to 2 (“1000万, ボルバ|キア).

Two steps were needed past the lattice. The unknown rows' contexts are
used by no dictionary row, so the joining tables had no group for them:
they are now keyed by the rows' own part of speech and counted on the
Tatoeba sentences with unknown words in the path (98.91 → 99.01). And the
strip took the longest dictionary word inside an unknown run (グレズ in
グレズリー) when no word ended on a boundary; it now takes the analyser's
unknown word whole first (`stemmer.lua` `word_at`; 82.41 → 82.58).

The katakana words (T020, SC-004). Spec 033's review counted 14 sentences
worse because of unknown katakana, and named three of them. So the cause is
measured directly here: of GSDLUW's 313 all-katakana units, how many the
strip cuts inside.

| | Units cut |
| --- | ---: |
| Without unknown words | 63 |
| With them | 51 |

Of the 51, the strip on MeCab's analysis cuts 50 as well. Thirteen contain
・ (シラノ・ド・ベルジュラック, which GSDLUW keeps as one unit); the rest are
compounds of words the dictionary has (ビデオセンタースタッフ, ベストアルバム:
GSDLUW's long units, research R10) or names made of them (ニノ, カリオペ).
The one the MeCab-backed strip keeps whole is ボルバキア (test-s302). Of
spec 033's named three: ストラスバーグ is now whole in its sentence
(test-s124; a short phrase alone still reads ス|トラス|バーグ, recorded in
`test_unknown_words`), オススメ is still cut by both strips, and まじめ|に is
not katakana.

The published corpus with these tables (0.70.50, 202610030001): 289.2 MB
compressed (303,273,987 bytes), 948,699,136 bytes uncompressed; 3,505 bytes
more than the one before it.

Numbers (2026-10-02, after T018). UniDic stores each digit as a word, so the
analyser and MeCab both cut 2010 as 2|0|1|0, and GSD writes numbers whole: 53
of the 121 sentences the analyser does not split exactly differ only between
digits. Counting numbers whole, the analyser splits 475 of 543 exactly and
MeCab 483 of 543.

Speed (T019), five interleaved pairs on one machine, the unknown-word table
renamed away and back: 8.88-10.69 ms a line without, 8.64-11.07 with, means
9.67 and 9.80 (1.01x; SC-005 allows 1.2x). The machine ran slower than spec
033's 5.6 ms throughout; the pairs are what compares.
The fault: a character no row has as its surface (チ, 抑, 漫 - twelve in the
corpus) was answered by `lookup_first`, which matches `surface = ? OR lemma
= ?`, and the row's own surface came back (池, そもそも, すずろ). Test-s119
then scored no cuts. Tests: `Lemmatizer.SurfaceIsTheTextItCovers`,
`test_word_joins` `test_TheAnalysisSpellsItsInput`.

The cuts the analyser and MeCab dispute on GSD, by cause
(`mecab_reference.py --causes`, T004):

| Cuts | Cause |
|---:|---|
| 70 | an unknown run of katakana, Latin letters or digits cut a character at a time (そのモ\|サ, A\|dPlanner) |
| 65 | one sentence the analysis does not spell: test-s119 reads the チ of パク・チウォン as 池, so it scores no cuts (spec 034 R2) |
| 20 | the own analyser right where MeCab is wrong |
| 15 | the rest: kanji numbers (三\|百万), ず\|っと, 引き\|抜く, 一\|日 |

The strip's timing in the same run: 7.08 ms a line (the machine was busier
than spec 033's 5.6; later timings are compared within one session).

## Spec 037: the analyser, round two

A run of digits is one word (2026-10-03). UniDic stores each digit as a
word; GSD writes every run of two or more digits whole (124 of 124 in its
test text), each separator as a unit of its own (6 of 6) and the counter
after a number as its own unit (216 of 220). The rule is the numeric class's
`whole` flag in `char_classes.lua`, and the lattice seals a run so that
nothing starts or ends inside it.

| Date | What | Analyser F1 (GSD) | Exact | MeCab | Strip F1 (GSDLUW) |
|---|---|---:|---:|---:|---:|
| 2026-10-03 | before (spec 034's last) | 99.01 | 422/543 | 98.88, 421/543 | 82.58 |
| 2026-10-03 | a number is one word | 99.59 | 476/543 | 98.88, 421/543 | 82.58 |

Floor raised: analyser 99.59 (99.5923). The strip does not change: digits
are not Japanese text to it.

A choice is tuned on GSD's development text, never on the test text it is
judged by (2026-10-03). `py -3 tools/fetch_grammar_cases.py gsd ud` writes
both; `KAIWA_BOUNDARY_TEXT=dev` runs `test_word_boundaries.lua` on the
development text, writes `dev-boundaries-*.txt`, and judges no floor.

| Date | Text | Analyser F1 (GSD) | Exact | Strip F1 (GSDLUW) |
|---|---|---:|---:|---:|
| 2026-10-03 | development, a number is one word | 99.30 | 413/507 | 81.76 |

The bare words (US2, 2026-10-03). Measured first, the four had two causes,
not one:

- せん and せずに are JMdict headwords (千, and an adverb), so the card leads
  with them unless the book check names the verb. It could not: the
  analyser's cheapest reading opens with the causative auxiliary せ, and so
  does its reading by word costs. The reading the books give, せ as 為る,
  is the analyser's too, at 7059 (せず, せずに) and 7710 (せん) more.
- 来させる is no headword; the card weighed 来る against 来す and refused
  来る's class. 来させる matched the ichidan suffixes as 来 + させる (来る in
  kanji is written like an ichidan verb), so 来る came as an ichidan
  candidate, and JMdict files it as a kuru verb.

`Morph.readings(text, margin)` gives the analyser's readings costing at most
the margin more than its cheapest, cheapest first
(`Grammar::Lemmatizer::readings`); the path a line takes is still the
cheapest. Where the cheapest reading of a word looked up alone opens with an
auxiliary, the book check (`unidic_reads_as`, stemmer.lua) asks the first
reading within `Stemmer.readingMargin` that opens with a word: not an
auxiliary, a particle or a suffix. It replaces the word-costs reading spec
033 asked (したがる's し as 為る is 193 more). And a base JMdict files as a
kuru or suru verb is listed as irregular too, whatever matched it
(`Stemmer.getPlainForms`).

The margin, by `tools/reading_margin.lua`: the word the card leads with
(`Stemmer.bookLemma`, else `getBestPlainForm`) against UniDic's lemma, for
every verb and adjective form of UD GSDLUW, chosen on the training and
development splits:

| Margin | 0 | 1000 | 2000 | 4000 | 6000 | 8000 to 100000 |
|---|---:|---:|---:|---:|---:|---:|
| training, 5172 forms | 4576 | 4576 | 4578 | 4578 | 4580 | 4580 |
| development, 541 forms | 474 | 474 | 475 | 475 | 475 | 475 |

Every change the margin makes is a right one (たった -> たつ, ついている ->
つく, ぬって -> ぬう, ついてる -> つく) and nothing moves from 6000 to 100000:
the guards carry the precision (a headword, a chain the dictionary
confirms, a cheapest reading opening with an auxiliary, a reading opening
with a word). The margin is 8000, on that plateau and wide enough for せん.
Reported on the test split: the card leads with the form's lemma for 539 of 625
(537 before), two right changes and none wrong.

Grammar corpus: 51 of 59 families covered (from 48): negative_zu,
negative_nu and te_form; causative now resolves on the analyzer path too, and
causative_passive's 来させられる on every path. None regressed. Still partial,
by cause:

| Cause | Families: example -> what the path answered |
|---|---|
| A headword of its own leads (dictionary-first, #290) | aspect_compound: 飛び出した -> 飛び出す; potential: できる; potential_uru: ありえない -> ありえる (stemmer); causative / causative_passive: させる, させられる |
| The owner's decision on bare stems (spec 030 T045) | continuative_stem: 話し, 読み, し, 来; imperative: くれ |

A word the chains reach only as a bare stem (2026-10-03, after 0.70.52).
したり and 来たり gave したる and 来たる, each reached only as a masu stem
(したり as したる's stem), over the chain that reads them as ～たり forms of
する and 来る. A bare stem is a noun as often as a verb, as the book check
already holds; `getBestPlainForm` now prefers a validated chain that reads
the word as a form over a catalog word the chains reach only as its stem.
Where no such chain exists (話し, 読み) the catalog answer stands.

| UD GSDLUW forms, the card's word right | Before | After |
|---|---:|---:|
| training, 5172 | 4579 | 4589 |
| development, 541 | 474 | 475 |
| test, 625 | 539 | 542 |

Every change but one is right (見られ -> 見る, 行われ -> 行う, 持たせ ->
持つ: a passive or causative stem was answered as its headword); 呼ばれ
went from one wrong answer to another (呼ばれる -> 呼ばる, the imperative
of 呼ばる, where UD has 呼ぶ). Grammar corpus: representative_tari to
covered, 52 of 59 families; none regressed.

Kanji numbers, measured and left (2026-10-03). GSD cuts a run of kanji
numerals as BCCWJ does: a coefficient and a small unit are one unit (三十,
二百, 数千, 何百), a digit after them is its own (十|三, 二十|七), and so is a
large unit (三百|万, 二|万|五千). The analyser cuts every character (三|百|万):
every numeral has a dictionary row, so the numeral class never offers a word
of its own, and offering the whole run (三百万) would not be GSD's either.
The runs are rare: 37 of two or more characters in the training split, 6 in
the development text, 4 in the test text, where the analyser differs on 2
(三百|万, 何百|万: about two more sentences split exactly). Building GSD's
rule would put a grammar of numerals into the lattice (digits, small and
large units as kinds of their own, cuts sealed and forced between them) for
cuts no learner sees: the strip and the card take their words from the
dictionary. Not built; the measurement is here for whoever weighs it again.

The strip's speed, three interleaved pairs of the boundary suite, the
stemmer before and after: 7.03, 6.70, 6.74 ms a line before, 6.84, 7.02,
6.46 after, means 6.82 and 6.77 (0.99x; SC-004 allows 1.2x). Its splitting
is unchanged: the near readings are asked only where a word's form is
decided, and the boundary scores are as above.

## The card's word, after 0.80.1 (2026-10-03)

A measurement first: on UD GSDLUW's verb and adjective forms (each joined
to the auxiliaries after it, with UniDic's dictionary form), the word the
card leads with - `Stemmer.bookLemma`, else `getBestPlainForm` - against
the form's lemma. Before, on the training split: 583 of 5172 wrong (11%).
By cause: 154 with no dictionary form at all (compound verbs JMdict lacks:
闘い抜いた, 訴え続けて; honorific expressions); 109 potentials UD files as
verbs of their own (奪える) where the books read the verb (奪う); 92
passive and causative headwords leading (された -> される, where UD and the
books say する); 45 UniDic's ～ずる spelling of a ～じる verb; 24 なって -> なく
and やった -> やく; a few rare words beating common ones (いました -> 忌む,
呼ばれ -> 呼ばる). The suite `test_ud_lemmas` now holds it, with the three
differences that are the book's counted apart (potential, ～ずる, kana
script) and a floor on the test split (`KAIWA_CASES=train|dev` for the
others).

What changed, each measured on the training and development splits and
reported on the test split:

- 行く's って and った stay with the Iku/Yuku class (the godan catalog
  pooled every sample's suffixes, so なって was offered なく, which as a
  surface is cheap enough to win): +15 / +5 / +7, nothing broken.
- Among the readings the dictionary confirms, the one the analyser reads
  the word as wins, when it reads it one way: its cheapest reading names
  the word, and the word is ambiguous - the heuristics decide - where that
  reading supports two candidates (持ち続けて: 持つ and 持ち続ける) or another
  reading within the margin supports a different one (あつかった: 扱う, then
  厚い and 暑い; 掛け合わせて: 掛け合う, then 掛け合わせる 784 dearer). A
  headword among the candidates that is a lexicalised form of the chosen
  word keeps the word (向いています is 向いている's, 出てきた 出てくる's:
  dictionary-first, #290) unless the form is a voice form (された is する's:
  T045). The short-causative shortcut of spec 032 T027 fires only for the
  passive of a short causative, and only over that short causative
  (いました was 忌む's through it; 明かした is 明かす's own).
- The book's reading of a headword carries to its voice forms: 打たれる
  leads with 打つ (T045), so 打たれた does; された, 行われた, 知らせない,
  思えない.
- A compound JMdict lacks is read by the analyser in its parts, and its
  chain validates by the last part's class (`compound_class`): a verb's
  stem and a verb, an adjective or a suffix that inflects (闘い抜く,
  伝えきる, 分かりやすい, お悔やみ申し上げる), or nouns, or a stem, and する or
  できる (追加編制する, 口コミする, お伝えする). A guess the chains make of the
  same word is not one (赤いる is 赤 + 居る, 実施さる 実施 + 去る, 併記す
  併 + 記す): the shapes are the two above, nothing looser. The card's
  analysis (WordAnalyzer) asks it through `Stemmer.compoundPos`.

| The card's word right | training, 5172 | development, 541 | test, 625 |
|---|---:|---:|---:|
| before | 4589 | 475 | 542 |
| 行く's suffixes | 4604 | 480 | 549 |
| all of the above | 4873 | 507 | 582 |

On the test split: 582 right, 23 the book's (14 potentials, 9 ～ずる), 20
wrong. The wrong: honorific patterns with a particle inside (お取りになる),
ambiguous bare words (いってきました: 言う or 行く), and UD's lemma for a
lexicalised ている or てくる headword where the card leads with the headword
(変わっていた: 変わる, ours 変わっている). The strip's splitting is unchanged
(the scan does not ask getBestPlainForm); its speed, three interleaved pairs
with the stemmer before and after: 8.26, 8.53, 6.73 ms a line before, 8.30,
8.43, 6.47 after (0.99x).

2026-10-11 (spec 040): dictionary register labels extend compound validation
for humble noun + verb forms and guarded お + stem + に + honorific verb
forms. Voice readings also carry through the first validated chain of an
auxiliary stack, rather than only through a generated catalog answer.
No failing training/development surface was added; the 82-case golden lemma
corpus includes positive register/voice cases and the existing fabricated-word
guards. Owner decision: isolated bare stems keep dictionary-first behavior.

| Current lemma result | correct | book-policy differences | wrong |
|---|---:|---:|---:|
| training, 5172 | 4884 | 126 | 162 |
| development, 541 | 508 | 17 | 16 |
| held-out test, 625 | 585 | 24 | 16 |

The held-out floor is now 585. The 24 book differences are 15 potentials and
9 ～ずる spellings. Remaining failures include ambiguous verbs (行く/行う),
lexicalised auxiliaries, competing ～す/～する headwords and unsupported
compounds; `third_party/results/ud-lemmas-test.txt` records all 16.

Boundaries: a run of Latin letters is one word (`char_classes.lua`, ALPHA
`whole`): SMBC and GCI were cut a letter at a time, 16 of the 102 cuts GSD's
test text disputed.

| Date | What | Analyser F1 (GSD) | Exact | Strip F1 (GSDLUW) | Dev F1 | Dev exact |
|---|---|---:|---:|---:|---:|---:|
| 2026-10-03 | a run of Latin letters is one word | 99.65 | 481/543 | 82.58 | 99.37 | 420/507 |

Floor raised: analyser 99.64 (99.6480). The katakana middle dot, measured
and left: GSD cuts パク|・|チウォン, the analyser keeps the name whole (UniDic's
katakana class holds the dot). Cutting it: analyser 99.67, 484 of 543; the
strip 82.55 (below its floor) and 81.71 on the development text, a name
with dots in three "no entry" pieces. The reader's view wins; not changed.

The remaining disputed cuts, by cause: kanji proper names UniDic lacks
(淳|介, 宝|智山: 32), katakana names made of dictionary words (16), words
joined in English (BAD|TIMES, Ad|Planner: 8), hiragana names and rare words
(8), kanji numbers (2).

## Patterns from the books, reviewed in batches (2026-10-04)

The owner is not the person to confirm 2,069 patterns of 日本語文型辞典
(2026-10-04: "we will need help of community or hire a pro"), so the accept
loop runs in batches a reviewer can take without the tool or the book:

1. `tools/grammar_corpus/jamashii_rank.py` ranks the book's index entries by
   how often each form occurs in UD GSD (train, dev, test: about 8,000
   sentences) and the Tatoeba sentences in the corpus, and sets aside the
   patterns `constructions.lua` already explains.
2. `tools/grammar_corpus/jamashii_batch1.py` is the first batch: 105
   families of the most frequent patterns the card does not explain, each
   with its forms, the book's index entries (number and pages), a meaning
   drafted in our own words, how sure the draft is, and what to search
   Tatoeba for. `jamashii_build.py` adds the two or three shortest Tatoeba
   sentences that show each (with their English where linked; CC BY 2.0
   FR, as the app shows them) and writes
   `third_party/results/jamashii-batch1.json`.
3. `make_review_page.py` writes the review page from it, published as an
   artifact (KaiwaLens Pattern Review): one card a family, accept / edit /
   reject with a comment, the reviewer's decisions kept in the page's
   store when the reviewer has an account on it and in the browser always,
   with a copy-out as text for anyone else. Each card also carries what
   the book says about the entry, as mokuro read it from the cited pages
   (rough, and marked so): the owner's reviewers may see the book (owner,
   2026-10-04), and the page is private, shared with them alone; the text
   is in the page, never in the repository.
4. `tools/grammar_review_import.py <batch.json> <decisions.json>
   --reviewer "<name>"` brings the decisions back: an accepted or edited
   family becomes one pattern entry in `jamashii.lua`, cited to every index
   entry of the family, with the meaning as accepted and the examples the
   page showed (origin `supplied`); a rejection is logged and nothing is
   written. Every decision goes to the book's `review.log` naming the
   reviewer, so the rule of spec 030 holds: nothing the tool read enters the
   corpus unless a person accepted it, and no text of the book does - the
   batch holds forms, page numbers and our own words.

After an import, each accepted pattern still needs its `constructions.lua`
entry (variants, guards, a test case) before the card explains it; the
corpus entry's `catalogue` field names it, and `test_grammar_corpus` holds
the two together.

## Spec 038: the engine tables and the start (2026-10-04)

A one-off command paid for the whole engine before it answered one word:
`kaiwa_cli --lemma 食べた` took 12.7 s (three runs: 14.5, 12.7, 12.8;
spec 038 research R4). Where it went, measured on the log's timestamps:

| Part | Before | After |
|---|---:|---:|
| The analyser's surface index, built from 862,000 UniDic rows | 4.7 s | read from the corpus, 58 to 66 ms |
| The tokenizer's set of every JMdict word, built by SQL | 1.1 s | read from the corpus, 22 to 23 ms |
| `ANALYZE` at every open, inside `ensureIndexes` | 1.8 s | only when the corpus has no statistics; the published corpus carries them |
| `preload()`: every table of the corpus read to warm the cache | 3.3 s | not on a one-off command (the application's warm-up thread keeps it) |

The two tables are blobs in the corpus now (`EngineTables`,
`contracts/engine-tables.md`): `unidic.surfaces` 36,468 KB (674,927
surfaces, 861,865 context rows, and each row's word, 357,757 of them, for
spec 038 T028) and `jmdict.surfaces` 14,347 KB (465,446 surfaces). They are
derived after an import of UniDic or JMdict, 5.8 s, and checked when the
corpus is published; a corpus without them, or with tables of other
dictionaries, is refused at open and the application offers the current
corpus.

The start after, on the corpus as published (`--make-reader-corpus` to a
copy, then `--corpus` the copy), three runs: 0.36, 0.24, 0.28 s; on the
development corpus 0.35, 0.33, 0.28 s. SC-002 (under 1 s) holds. The file
was in the operating system's cache, having just been written; a start after
a reboot reads the two blobs (51 MB) and the pages the lookup needs from the
disk.

**The long-running mode** (`kaiwa_cli serve`, `test_cli_serve`): a thousand
`split` requests of Tatoeba sentences, spread over the collection, piped to
one process, each answer timed by `--timing`. Four runs: median 4.34, 4.47,
5.61 and 6.60 ms a request, the 90th percentile 10.5 to 20.5 ms, 5.5 to 9.4 s
in all, by how busy the machine was. SC-001 (a median under 5 ms) holds on
two of the four; the speed work of US4 is to bring it under on every run.
The suite's floor, 10 ms, catches a regression, not the noise.

**The speed work** (US4). The profile of research R4 is measured again by
`tools/profile_engine.lua` (`kaiwa_cli script tools/profile_engine.lua`), at
the application's log level: the research's own figures were taken at the
command line's debug level, which formatted a line for every dictionary
lookup (0.77 ms a sentence, about 7 ms a line). On 2026-10-04:

| What | Before | After T027, T028, T029 |
|---|---:|---:|
| The strip, a line of UD GSDLUW (at most 40 characters) | 5.75 ms | 3.85 ms a line |
| The strip's crossings into the dictionary, a line | 453 | 179 |
| The analyser, a sentence of UD GSD | 0.661 ms | 0.254 ms a sentence |
| The analyser, a character (20 to 320 characters) | 17 us | 6 us |
| `serve`, a request (median of a thousand) | 4.34 to 6.60 ms | 2.89 to 3.65 ms a request |

The analyser's time grows linearly with the line, 16.7 to 18.9 us a
character from 20 to 320 characters before and 5.8 to 6.7 after: the
research's first hypothesis, that rebuilding the rest of the line at every
position made it quadratic, was refuted, and the rebuild went anyway (T029).
MeCab takes 0.11 ms a sentence on the same text (fugashi, best of 5).

Each change against the build before it, three interleaved pairs. The
machine was busy, which is why the before figures sit above the table's;
the ratios are what count:

- T027, the scan's dictionary lookups answered from the corpus's map, a
  position's prefixes in one crossing (`JmdictSearch.idsOfPrefixes`), a
  spelling's two lookups in one (`idsOfSpelling`): the strip 9.60 -> 4.67,
  8.81 -> 4.28, 8.21 -> 3.92 ms a line, 0.48 to 0.49x; 453 crossings a line
  became 179.
- T028, the analyser's kept rows read from the engine table's words, not
  queried one at a time: 0.468 -> 0.339, 0.560 -> 0.320, 0.460 -> 0.291 ms
  a sentence, 0.57 to 0.72x.
- T029, the lattice's buffers kept between calls, the rest of the line a
  view of one UTF-8 copy, the surface index held by the search: 0.311 ->
  0.276, 0.339 -> 0.254, 0.324 -> 0.243 ms a sentence, 0.75 to 0.89x.

SC-004 asked the analyser for half its 0.77 ms and the strip's line under
5 ms: 0.254 ms, 0.33x, and 3.85 ms. Every floor held after each change:
`test_word_boundaries` (the analyser's F1 99.65 and 481 exact, the strip's
82.58), `test_ud_lemmas` (582), the scan's, the joins' and the unknown
words' suites, `analyser_tests`. Nothing was added; THIRD-PARTY-NOTICES.md
is unchanged. `serve` now holds SC-001's 5 ms as its floor; on the spec's
last build, three runs of the thousand took 3.16, 3.17 and 3.16 ms in the
median, the 90th percentile 7.50 to 7.94 ms, 3.8 to 4.1 s in all.

What the tables answer is what the SQL answered:
`EngineTables.SurfaceCostsAgreeWithTheCorpus` compares the index with
UniDic at every position of three lines (54 positions), and
`JmdictSurfacesAgreeWithTheCorpus` the map with `id_by_kanji` and
`id_by_reading` for 200 kebs and 200 rebs. The tokenizer's suites (29
cases) and `test_cli_words` pass on them.

**Published** with 0.80.4 on 2026-10-04, the corpus 202610041844: 954.4 MB,
304.2 MB compressed, where 0.70.50's was 904.8 MB and 289.2 MB. The 49.6 MB
more are the two tables, and the download grows by 15.0 MB. Fetched back
from kaiwalens.org with `kaiwa_cli dict fetch-corpus` (49 s, its checksum
the manifest's), it answers `lemma`, `split` and `analyze`, and a one-off
command starts on it in 284, 241 and 289 ms.

## The corpus's own cases

`tests/data/grammar/cases.lua` is generated (`py -3 tools/grammar_corpus.py
cases`, which runs `tests/lua/grammar_corpus_cases.lua`) from every family
the rule chains cover: each family's generators (the inflector methods it
names) applied to our fixed lemmas per class, plus the family's own
examples; each case is kept only if the chains resolve it today, and the
rest are written to `third_party/results/cases-dropped.txt` as the rule
table's backlog. `test_deinflect.lua`'s `test_CorpusCases` runs the list.
First generation, 2026-09-29: 247 cases; 6 dropped: the forms of いい
(よかった, よく, よくて, よくない, よくなかった resolve to よい, not いい)
and 泳いじゃう (the てしまう contraction has no いじゃう → ぐ rule).
Generating it found the two adjective inflectors sharing one global table
(いい conjugated as a な-adjective when both were loaded): fixed. Second
generation the same day, after the rule table grew: 520 cases, the same 6
dropped. Third, 2026-10-02, after the Yomitan and five-set work: 541 cases,
none dropped - いい's よ forms and 泳いじゃう have their rules now. It also found the ichidan inflector's `pastPresumptiveForm` giving
食べらしい for 食べたらしい (the た was missing): fixed; the form is a
らしい one and no longer stands as the だろう family's generator.

## Yomitan's cases, as a cross-check

[Yomitan](https://github.com/yomidevs/yomitan) tests its Japanese
deinflection rules with a hand-written list of about 1,400 cases (a headword,
an inflected surface, its class, the expected chain), in groups by verb
class. Its rules are built the way ours are, so the list is a check on our
engine. It is GPL-3.0 and KaiwaLens is MIT, so the list is **fetched, never
committed**: `tests/data/grammar/third_party/` is ignored.

Procedure:

    python tools/fetch_yomitan_cases.py
    build/bin/kaiwa_cli script tests/lua/test_yomitan_cases.lua

The script pins the commit it fetches (`COMMIT` in it). The test deinflects
every valid case's surface and requires every one to reach its headword in
its class (since 2026-10-02; until then it held a floor on the count).
Yomitan's reason names are not compared: the two tables name things
differently. Their invalid cases (すます for する, くない for くる: forms
that must not resolve) are asserted too: none may. A run writes its failures
beside the fetched file, `failures.txt`.

The corpus's own case list, `cases.lua`, is generated from the families
(`tools/grammar_corpus.py cases`, research R11) and run by
`test_deinflect.lua`; the fetched list stays as the cross-check only.

Recorded results:

| Date | Yomitan commit | Valid cases in our classes | Passed | Rate |
|---|---|---:|---:|---:|
| 2026-09-29 | 77e20042 | 1257 (of 1330 fetched; 73 are ～ずる verbs) | 727 | 57.8% |
| 2026-09-29, after spec 030's Phase 3 and 5 (citations on every group, no rule changed) | 77e20042 | 1257 | 727 | 57.8% |

The first run's failures, by group: the irregular verbs lose most (257 of
363: the する and 来る paradigms, many in kanji spellings and honorific
forms), then the ～え slang forms (28 of 45), the historical kana spellings
(23 of 23, not a target), the honorific ～ます verbs (9 of 9), the ～ん
slang (6 of 6) and ～ないでいる (2 of 2); the plain verb classes pass about
three in four each, and their failures cluster on the same few chains. The
per-chain breakdown is `failures.txt` after a run.

Rerun 2026-09-29 after the S1 backlog went into the rule table (the kanji
来る paradigm, する's stems, nine new groups): **837 of 1257 (66.6%)**, from
727; the floor in `tests/lua/test_yomitan_cases.lua` is raised to 837. The
gaps left are mostly the historical kana, the honorific ます verbs, n-slang
and the irregular-verb group's kanji spellings.

Made whole 2026-10-02 (owner: "we need to pass these tests in full"):
**1330 of 1330**, the 73 ～ずる verbs included, and none of the 34 invalid
cases resolves. What it took, all in `transforms_ja.lua`:

- a `vz` class for the ～ずる verbs (論ずる), matched to JMdict's "zuru
  verb" in the stemmer;
- spellings derived at load from the rules already there, so a form added
  for one is had by all: 來 for 来, 為る for する (為ます, 為れる, 為させる),
  ～ずる on する's forms (論じます, 論ぜず), and the historical は row of the
  う-verbs (思はない, 思ひます, 思へば);
- new groups: the polite ～まして, ～ましたら, ～ますれば, ～ますまい; the
  historical volitional (行かう, 食べやう) and dictionary form (思ふ); the
  classical ～む; ～んかった; the ら・れ to ん contraction (わかんない);
  the ウ音便 with its own て and た states (のたもうた, 思うたら);
- forms added to their groups: the honorific godan verbs' い stem
  (いらっしゃいます, ございます), ませんかった, ゐる, いじゃう, 来ちゃう,
  出来る, 為られる, ぜられる, なぬ, なざる, ～にゃ, 話さす, 来さす, 気,
  からう, ～や for ～えば, ～っか after the clipped volitional, the rough
  ～え adjectives from one table (すげえ, さみい, つええ, まっぜえ);
- two conditions corrected: すぎる and ～んとする conjugate, so they take
  their own forms (食べすぎた, 食べんとしません).

| Date | Yomitan commit | Valid cases | Passed | Rate |
|---|---|---:|---:|---:|
| 2026-10-01 | 77e20042 | 1257 (the 73 ～ずる apart) | 845 | 67.2% |
| 2026-10-02 | 77e20042 | 1330 | 1330 | 100% |

## Five more projects' tests (2026-10-02)

The owner, after Yomitan's list passed: "Lets harden the engine." Five more
sets, converted to one shape by `tools/fetch_grammar_cases.py` and run by
their own suites through `tests/lua/external_cases.lua`. Every case must
pass; a run writes its failures to `third_party/results/<set>-failures.txt`.

| Set | Suite | Licence | Kept | Cases | First run | Now |
|---|---|---|---|---:|---:|---:|
| 10ten Ja Reader, deinflect.test.ts | `test_10ten_cases` | GPL-3.0 | fetched | 233 (5 must not) | 73.4% | 100% |
| JMdictDB's conjugation table on sample words | `test_jmdictdb_cases` | GPL-2.0+ | fetched | 1794 | 76.2% | 100% |
| UD Japanese GSDLUW: verb + its auxiliaries | `test_ud_cases` | CC BY-SA 4.0 | fetched | 5805 | 47.0% (converter) | 100% |
| kamiya-codec | `test_kamiya_cases` | Unlicense | committed | 197 | 81.7% | 100% |
| jp-verb-deconjugator (with the dictionary) | `test_deconjugator_cases` | MIT | committed | 194 | 88.1% | 100% |

Left out on purpose, each with its reason in the converter: ten rows of
JMdictDB's table that are wrong (the kana 来る rows carry the wrong stem,
くますなら for きますなら; 買わかったら drops な), two typos in the
treebank's text (まいりますた), and the conjugators' bare stems (買わ,
泳ご), which are not words. Five deconjugator phrases are forms of two words
where the source names one (放った: 放る or 放つ; 変わらなくて: 変わる, or the
entry 変わらない where the app stops by design); the case lists both.

What they took, beyond the rules the Yomitan pass added:

- the engine: a group may be `once` (見させさせる is not 見る's), `whole`
  (the copula's forms, ある's ない) or `scan = false` (静かに reads as 静か,
  but 元気になる stays 元気 | に | なる); a rule may name the endings its
  result may not have (見ていて is not 見ていく's て); katakana is read
  through its hiragana (走りマス, ヤラレチャッタ, ハチキレてしまう);
- the classes n-vs (仕事なさる, お願いいたします) and cop (だった, でした);
- groups: the benefactives (てあげる, てくれる, てもらう, ていただく,
  てくださる, てやる, て差し上げる), ていらっしゃる, ～ませ, ～です after an
  adjective, ～なら after a finished form, ～べき, the copula's eight;
- forms: the honorific verbs' stem and imperative (いらっしゃい), the special
  する verbs' godan forms (愛さない, 発そう), ませんで, なかったら and
  ましたら through the た state, ～なく, ～なかろう, ざるを得なかった,
  なければならない, て行く・て来る・て見る, Kansai てまう, adjective +
  ながら, 良さそう, 逝った, いい's よ forms;
- the normaliser: stretch marks out with っ kept (なってま～す);
- the stemmer: a ～ずる verb ranks after its ～じる twin and いい after よい;
  between an ichidan and a godan guess that are not forms of each other the
  more frequent wins (おいておく is 置く's); a word UniDic opens with an
  auxiliary is not evidence (せず is する's).
