# Architecture

This document explains how KaiwaLens is put together: the layering, the rules
that keep it that way, and the reasoning behind the less obvious choices. File
paths are real; if a claim here disagrees with the code, the code wins and this
document has a bug.

## The shape

One C++23 engine, two shells:

```
┌─────────────┐ ┌─────────────┐
│  kaiwa_app  │ │  kaiwa_cli  │
│ OCR overlay │ │  batch/CLI  │
└──────┬──────┘ └──────┬──────┘
       └───────┬───────┘
        ┌──────┴───────┐
        │  kaiwa_core  │  one shared library
        └──────┬───────┘
        ┌──────┴───────┐
        │  corpus.db3  │  one SQLite corpus
        └──────────────┘
```

- **`kaiwa_app`** — the overlay, on Windows, Linux and (as a developer build)
  macOS: screen-capture OCR (PaddleOCR/ONNX), hover-to-lookup, the word card,
  dictionary and grammar windows, Anki deck browser. The only shell that links
  OpenCV/ONNX; `kaiwa_bench`, the OCR benchmark, links them too. What only the
  operating system can do sits behind `src/kaiwa_platform` (spec 026).
- **`kaiwa_cli`** — scriptable access to everything, plus the batch tools
  (corpus generators, sentence search) that deliberately bypass the facade.

Kotoba Battle, the word game that was a third shell, lives in its own
repository since spec 029 ([github.com/Pugnator/KotobaBattle](https://github.com/Pugnator/KotobaBattle)),
with its own copy of this engine that drifts from it on purpose.

## Layers inside the core

Dependencies point strictly downward:

```
shells (ImGui windows — pure views, no lookup logic)
   │
engine layer      SnippetProcessor, WordAnalyzer
   │
facade layer      DictSearch: JMDICT / KANJIDICT / KANJI_SVG / TATOEBA /
   │              JLPT / UNIDICT / SYNONYMS — one class per corpus area
   │
pure modules      pitch_accent, kana_proc, antonym_ref,
   │              unicode_convert, furigana, kanji_similarity — std only
   │
storage           SQLite via SQLiteCpp; compilers build corpus.db3
```

The rules, all enforced by habit and review rather than tooling, in order of
how much they have paid off:

1. **Pure modules stay pure.** The pitch-accent math, the furigana
   alignment, the reading strip's layout — anything that is an algorithm takes
   plain data in and returns plain data out, deterministically, with no
   database, no settings, no UI. This is why most of the test suite runs in
   seconds without a corpus.
2. **Windows are views.** Every ImGui window reads engine state through
   getters and submits through one call. The proof this rule held is
   empirical: extracting the word game into its own executable took a
   ~300-line shell and zero engine changes.
3. **`KAIWA_API` marks the boundary; pImpl hides layout** for the classes
   whose internals churn (`WordAnalyzer`, `ConstructionFinder`,
   `MeCabTokenizer`).
4. **The corpus is read through the facade; batch work opens its own
   connection.** Hover-path lookups go through `DictSearch`'s prepared-
   statement caches. Table-scanning jobs (the corpus builders, sentence
   search) open a read-only `SQLite::Database` directly — they are scans,
   not lookups, and must not sit on the facade's locks.

## The grammar stack

The product claim is "see what grammatical construction something is, not just
a gloss." Three cooperating pieces deliver it:

- **Segmenter** (`nihongo/segmenter.hh`): a line as words, the one way every
  surface shows one: the OCR overlay, the watch strip, the card's examples
  and `kaiwa_cli --tokenize`. The words are the Lua scan's
  (`Stemmer.segment`), each the word a click there looks up, with the entry
  of the headword it validated against; the tokenizer below is what it falls
  back to. Until 2026-10-01 each surface split lines its own way.
- **Tokenizer** (`nihongo/tokenizer*`): maximum-match segmentation over a
  dictionary interface (`ITokenizerDict` — mockable, so the algorithm is
  tested without a corpus), refined by a UniDic minimum-cost lattice when the
  MeCab dictionary is installed (boundary F1 0.988 vs 0.922). Invariant relied
  on everywhere: token texts concatenate back to the input exactly — it is the
  geometry basis of furigana and of the reading strip.
- **Deinflection** (`lua/deinflection`, `lua/inflection`): a declarative rule
  table (62 rule groups on 2026-09-30, from ～ません to Kansai-ben ～へん,
  each citing the grammar-corpus family it serves, spec 030) that chains
  candidate dictionary forms, validated against JMdict — the dictionary is the
  morphology oracle that refutes false chains (あたらしい is not あたる).
- **Constructions** (`lua/grammar/constructions.lua`): a catalogue of some 80
  multi-morpheme patterns (～てしまう, ～ざるを得ない, ～ので…) with guard
  predicates — character-class attachment checks, deinflection confirmation,
  and dictionary-word rejection — because a wrong grammar annotation on a real
  card is worse than a missing one. The word card and the OCR popup draw these
  as bracketed, labelled spans.

Lua is embedded (bytecode compiled at build time, INCBIN'd into the library)
because the rule tables are contributor-editable data, not engine code.

## The corpus

One SQLite file, built locally from original sources on first run — the
corpus itself is never redistributed (a licensing decision, recorded in
`THIRD-PARTY-NOTICES.md`).

| Source | Tables | Used for |
| --- | --- | --- |
| JMdict | KanjiElement/ReadElement/Sense/GLOSS/POS/MISC | lookups, glosses, priority ranking |
| KANJIDIC | KanjiDict* | kanji facts |
| KanjiVG | KanjiVG* | stroke order rendering, kanji decomposition |
| JLPT lists (first-party) | JLPT | levels |
| UniDic | UniDic | MeCab lattice, lemmas, pitch accent (aType) |
| Tatoeba | Tatoeba* | example sentences |
| WordNet-ja | WordNetSynonyms | synonyms |

Per-dictionary **compilers** (`cpp/corpus/*_compiler.cc`) download, parse and
merge into the corpus; the defaults in `basic_settings.yml`, compiled into the
library, and the learner's `config.yml` in the settings folder decide which
dictionaries an install wants. A fresh install downloads the published corpus
instead, checked against its manifest's SHA-256; building from the sources is
the option in Settings. The
update flow is presence-checked, not just date-checked: a dictionary whose
tables are missing is re-imported even if its timestamp says current — the
timestamp records when we last imported, not whether the corpus still holds
the result.

JMdict's own `ke_pri`/`re_pri` priority tags double as the frequency model:
they rank homograph entries on the word card (とき leads with 時, not 斎) and
grade which words count as common.

## Testing philosophy

- **Pure modules get exhaustive unit tests** — determinism checks, refusal
  cases, edge inputs. No corpus, no UI, milliseconds.
- **Corpus-dependent tests declare their needs** via
  `KAIWA_SKIP_WITHOUT_DICTS(...)` and skip rather than fail when a dictionary
  is absent — the suite never rebuilds a developer's corpus to satisfy itself.
- **Claims are measured before they ship.** Performance tests distinguish
  reproducible slowness from I/O stalls by re-measuring rather than failing on
  one wall-clock outlier.
- **A person using the build is the acceptance test.** Unit tests prove the
  rules; the testbooks (`docs/testbooks/`) are where someone reads real text
  with the build and proves the product.

## Runtime and lifecycle

Library initialization is explicit: shells call `kaiwaCoreInit()` /
`kaiwaCoreShutdown()` (`kaiwa_runtime.hh`); loading the library has no side
effects (#366 — DllMain used to parse config under the loader lock).
Configuration is YAML per install; the application and the command line
share the install's corpus, and a command line pointed elsewhere (`--corpus`,
`--config`) touches nothing of the application's.

## Portability status

Windows (MSYS2 UCRT64/GCC) is primary. Linux (spec 026) is released as a
`.deb` for Ubuntu 26.04 since 0.70.43, on X11 and on Wayland through XWayland
and the desktop's portals; it is updated by installing the new package, not by
the program. macOS is a developer build (spec 028). The mobile port went with the
word game to its own repository. A design review of the library boundary and its
disposition — what was fixed, what was declined and why — is in
[docs/design-review.md](docs/design-review.md).
