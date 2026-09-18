# Architecture

This document explains how KaiwaLens is put together: the layering, the rules
that keep it that way, and the reasoning behind the less obvious choices. File
paths are real; if a claim here disagrees with the code, the code wins and this
document has a bug.

## The shape

One C++20 engine, three shells:

```
┌─────────────┐ ┌─────────────┐ ┌─────────────┐
│  kaiwa_app  │ │ kotoba_app  │ │  kaiwa_cli  │
│ OCR overlay │ │  word games │ │  batch/CLI  │
└──────┬──────┘ └──────┬──────┘ └──────┬──────┘
       └───────────────┴───────┬───────┘
                        ┌──────┴───────┐
                        │  kaiwa_core  │  one shared library
                        └──────┬───────┘
                        ┌──────┴───────┐
                        │  corpus.db3  │  one SQLite corpus
                        └──────────────┘
```

- **`kaiwa_app`** — the Windows overlay: screen-capture OCR (PaddleOCR/ONNX),
  hover-to-lookup, the word card, dictionary and grammar windows, Anki deck
  browser. The only shell that links OpenCV/ONNX.
- **`kotoba_app`** — the game suite as its own process, with its own installer,
  config and corpus. Its shell is ~300 lines because the engine was UI-free
  before the split; the battle window, stroke widget and lookup pipeline are
  the *same source files* `kaiwa_app` compiles. No OCR anywhere near it, which
  is also the dependency surface a mobile port needs (#360).
- **`kaiwa_cli`** — scriptable access to everything, plus the batch tools
  (corpus generators, sentence search) that deliberately bypass the facade.

## Layers inside the core

Dependencies point strictly downward:

```
shells (ImGui windows — pure views, no game/lookup logic)
   │
engine layer      KotobaBattle (pImpl), SnippetProcessor, WordAnalyzer
   │
facade layer      DictSearch: JMDICT / KANJIDICT / KANJI_SVG / TATOEBA /
   │              JLPT / UNIDICT / SYNONYMS — one class per corpus area
   │
pure modules      kotoba_* generators, pitch_accent, kana_proc,
   │              unicode_convert, furigana, kanji_similarity — std only
   │
storage           SQLite via SQLiteCpp; compilers build corpus.db3
```

The rules, all enforced by habit and review rather than tooling, in order of
how much they have paid off:

1. **Pure modules stay pure.** A game generator, the pitch-accent math, the
   furigana alignment — anything that is an algorithm takes plain data in and
   returns plain data out, deterministically under an explicit seed, with no
   database, no settings, no UI. This is why the test suite (500+ assertions)
   runs in seconds and why game logic gets 100- and 200-seed sweeps.
2. **Windows are views.** Every ImGui window reads engine state through
   getters and submits through one call. The proof this rule held is
   empirical: extracting the game into its own executable took a ~300-line
   shell and zero engine changes.
3. **`KAIWA_API` marks the boundary; pImpl hides layout** for the classes
   whose internals churn (`KotobaBattle`, `WordAnalyzer`,
   `ConstructionFinder`, `MeCabTokenizer`).
4. **The corpus is read through the facade; batch work opens its own
   connection.** Hover-path lookups go through `DictSearch`'s prepared-
   statement caches. Table-scanning jobs (pack generators, the loanword
   pairing) open a read-only `SQLite::Database` directly — they are scans,
   not lookups, and must not sit on the facade's locks.

## The grammar stack

The product claim is "see what grammatical construction something is, not just
a gloss." Three cooperating pieces deliver it:

- **Tokenizer** (`nihongo/tokenizer*`): maximum-match segmentation over a
  dictionary interface (`ITokenizerDict` — mockable, so the algorithm is
  tested without a corpus), refined by a UniDic minimum-cost lattice when the
  MeCab dictionary is installed (boundary F1 0.988 vs 0.922). Invariant relied
  on everywhere: token texts concatenate back to the input exactly — it is the
  answer key of the Sentence Builder game and the geometry basis of furigana.
- **Deinflection** (`lua/deinflection`, `lua/inflection`): a declarative rule
  table (70+ families, from ～ません to Kansai-ben ～へん) that chains
  candidate dictionary forms, validated against JMdict — the dictionary is the
  morphology oracle that refutes false chains (あたらしい is not あたる).
- **Constructions** (`lua/grammar/constructions.lua`): a catalogue of 79
  multi-morpheme patterns (～てしまう, ～ざるを得ない, ～ので…) with guard
  predicates — character-class attachment checks, deinflection confirmation,
  and dictionary-word rejection — because a wrong grammar annotation on a real
  card is worse than a missing one. The word card and the OCR popup draw these
  as bracketed, labelled spans.

Lua is embedded (bytecode compiled at build time, INCBIN'd into the library)
because the rule tables are contributor-editable data, not engine code.

## The games

Nine modes share one architecture, the **Crossword pattern**, named for the
first mode built this way:

1. A **pure generator module** (`kotoba_crossword`, `kotoba_kanji_duel`,
   `kotoba_kanji_forge`, `kotoba_sentence`, `kotoba_pattern_hunt`,
   `kotoba_gairaigo`) — plain data in, a `Round` out, deterministic under a
   seed. All the interesting rules live here and are unit-tested with
   synthetic pools.
2. The **engine** (`KotobaBattle`) builds pools from the corpus on a worker
   thread, owns round lifecycle, scoring, XP/streaks/badges and persistence
   (`KotobaStore`, SQLite).
3. A **draw function** per mode in the battle window — pure view.

The design invariant across all of them is **fairness**: a distractor must
never be a defensible answer. The duel excludes lookalikes that share the
prompted meaning or reading; the loanword game excludes natives that share
any sense with the target; Pattern Hunt excludes patterns literally present in
the sentence. A round with two correct answers teaches distrust, and every
fairness rule is pinned by tests across seed sweeps.

Curriculum packs (`dicts/curriculum/`, YAML, INCBIN-embedded) scope the games
to a learner's actual textbooks — kanji answers by book lesson, sentence
vocabulary by the goi list, grammar patterns by book chapter — while
distractors still come from the full corpus.

## The corpus

One SQLite file, built locally from original sources on first run — the
corpus itself is never redistributed (a licensing decision, recorded in
`THIRD-PARTY-NOTICES.md`).

| Source | Tables | Used for |
| --- | --- | --- |
| JMdict | KanjiElement/ReadElement/Sense/GLOSS/POS/MISC | lookups, glosses, priority ranking |
| KANJIDIC | KanjiDict* | kanji facts, game prompts |
| KanjiVG | KanjiVG* | stroke order rendering, kanji decomposition |
| JLPT lists (first-party) | JLPT | levels, game filters |
| UniDic | UniDic | MeCab lattice, lemmas, pitch accent (aType) |
| Tatoeba | Tatoeba* | example sentences, sentence games |
| WordNet-ja | WordNetSynonyms | synonyms |

Per-dictionary **compilers** (`cpp/corpus/*_compiler.cc`) download, parse and
merge into the corpus; `basic_settings.yml` beside each executable decides
which dictionaries that install wants (the game ships a trimmed set). The
update flow is presence-checked, not just date-checked: a dictionary whose
tables are missing is re-imported even if its timestamp says current — the
timestamp records when we last imported, not whether the corpus still holds
the result.

JMdict's own `ke_pri`/`re_pri` priority tags double as the frequency model:
they rank homograph entries on the word card (とき leads with 時, not 斎) and
grade "common" for the games.

## Testing philosophy

- **Pure modules get exhaustive unit tests** — fairness sweeps over hundreds
  of seeds, determinism checks, refusal cases. No corpus, no UI, milliseconds.
- **Corpus-dependent tests declare their needs** via
  `KAIWA_SKIP_WITHOUT_DICTS(...)` and skip rather than fail when a dictionary
  is absent — the suite never rebuilds a developer's corpus to satisfy itself.
- **Claims are measured before they ship.** The loanword pairing was probed
  against the real corpus before writing the C++ (one shared gloss: 9,854
  junk pairs; two: 372 good ones), and the C++ port is checked to produce the
  same count. Performance tests distinguish reproducible slowness from I/O
  stalls by re-measuring rather than failing on one wall-clock outlier.
- **The played round is the acceptance test.** Unit tests prove the rules;
  a human playing the build proves the game.

## Runtime and lifecycle

Library initialization is explicit: shells call `kaiwaCoreInit()` /
`kaiwaCoreShutdown()` (`kaiwa_runtime.hpp`); loading the library has no side
effects (#366 — DllMain used to parse config under the loader lock).
Configuration is YAML per install directory; each shell owns its corpus
location, so the OCR app and the game never share state unless pointed at the
same directory deliberately.

## Portability status

Windows (MSYS2 UCRT64/GCC) is primary; the CLI and web server build on Linux.
The mobile path (#360) consumes the core as a statically-linked source
library — engine + pure modules + facade + SQLite + Lua, with the corpus
updater split into its own process first (#362) so curl/libarchive/libxml2
never reach the game binary. A design review of the library boundary and its
disposition — what was fixed, what was declined and why — is in
[docs/design-review.md](docs/design-review.md).
