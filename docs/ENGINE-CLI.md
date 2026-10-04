# The engine from the command line

`kaiwa_cli` answers what KaiwaLens's language engine makes of Japanese text, for a person at a shell and for other programs. It splits a line into the words a reader sees, analyses it into the dictionary's units, gives a form's dictionary form the way the reference books read it, explains the rule chains behind that, names grammar patterns, conjugates a word, and looks words and example sentences up. How the engine works is `docs/ENGINE.md`; this page is how to ask it.

Every answer is readable by default and JSON with `--json`: one object a line, in the shape below, which `tools/check_engine_cli.py` holds to what the program writes. The fields are version 1 of that shape.

## Running it

`kaiwa_cli` ships beside KaiwaLens: on Windows in the install folder (`kaiwa_cli.exe`), on Linux as /usr/bin/kaiwa_cli from the .deb, in a build tree as build/bin/kaiwa_cli. It reads the dictionaries KaiwaLens downloaded, the published corpus. On a machine without KaiwaLens, `kaiwa_cli dict fetch-corpus <path>` downloads it, and `--corpus <path>` uses it.

```
kaiwa_cli lemma 来させる
kaiwa_cli split --json 勉強しています
kaiwa_cli lookup 食べる --limit 3
echo 食べた | kaiwa_cli analyze --json
```

With a text, a verb answers it. Without one, it answers each line of its standard input, one answer a line in JSON, a blank line between answers for a person. A line may end in CR LF, and a byte-order mark at the start of the input is skipped. Everything written is UTF-8 without a byte-order mark. For Japanese on a Windows console, run `chcp 65001` first; a program reading the output needs nothing.

A one-off command takes about 0.3 s: the engine reads its tables from the corpus instead of building them.

## The verbs

| Verb | Text | Options | Answers |
|---|---|---|---|
| `split` | a line | | the words a reader sees, each with its dictionary form |
| `analyze` | a line | `--readings N` | the dictionary's units: lemma, reading, part of speech, conjugation; with `--readings`, the readings within `N` of the cheapest |
| `lemma` | a word | | the dictionary form the books give, else the engine's best, and whether the word is a headword |
| `explain` | a word | | every rule chain the engine finds, and what the dictionary validates |
| `grammar` | a span | | the grammar patterns in it, with their meanings |
| `conjugate` | a word | | its conjugation table, as the card shows it |
| `lookup` | a word or a reading | `--limit N` (10) | its JMdict entries: headwords, readings, parts of speech, senses |
| `examples` | a word | `--limit N` (5) | Tatoeba sentences using it, with their English |

`kaiwa_cli <verb> --help` explains a verb, with an example.

## Options

Every verb takes these:

| Option | What it does |
|---|---|
| `--json` | Answer as JSON, one object a line. |
| `--corpus <path>` | Use this corpus file instead of the configured one. |
| `--no-settings` | Ignore the settings file; the defaults, as shipped. |
| `--verbose` | Log at debug level. The log goes to log.cli.txt in KaiwaLens's state folder, never to the output. |

`kaiwa_cli --version` names the engine's version and the corpus's.

`explain` and `grammar` need no corpus: without one, `explain`'s chains say nothing about what validates, and the patterns are found by the rules alone. Every other verb needs the corpus, and a corpus older than the engine is refused with the corpus to fetch.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | every line was answered |
| 1 | a line could not be answered; the message, on the error output and in the JSON, says what to do |
| 2 | a verb or option the program does not have |
| 3 | the corpus could not be opened or is older than the engine; the message names the corpus to fetch |

With `--json`, an error is also an answer (`ok` false), so a reader of the output sees one shape; the exit code says whether every line was answered.

## The management commands

| Command | What it does |
|---|---|
| `kaiwa_cli dict update` | Import the dictionaries from their sources; one with `--dict NAME`, again with `--force`. |
| `kaiwa_cli dict list` | The dictionaries the settings configure. |
| `kaiwa_cli dict derive-joins` | Write UniDic's joining costs and unknown words into the corpus, without importing UniDic; `--unidic-dir` reads an unpacked archive. |
| `kaiwa_cli dict derive-tables` | Derive the engine's tables into the corpus from its dictionaries. An import does this itself. |
| `kaiwa_cli dict make-corpus <path>` | Write the published corpus, checked, to a file. |
| `kaiwa_cli dict fetch-corpus <path>` | Download the published corpus, as KaiwaLens does; `--manifest` names another. |
| `kaiwa_cli models update` | Download the current text recognition models; `--manifest` names another set. |
| `kaiwa_cli script <file>` | Run a Lua script with the engine loaded: the test suites. |
| `kaiwa_cli tools similar-kanji <file>` | Write a YAML pack of visually similar kanji; `--by-level` writes one file a JLPT level. |
| `kaiwa_cli tools find-sentences` | Tatoeba sentences by `--containing`, `--jlpt-floor`, `--known-ratio`, `--max-results`. |
| `kaiwa_cli tools tokens <text>` | The tokenizer engine's own tokens, for comparing its profiles (`--bidirectional`, `--frequency-weighted`, `--morph-recheck`). |
| `kaiwa_cli convert <text>` | Romaji into kana (`--katakana`, `--hiragana`), kana into romaji (`--romaji`) or kiriji (`--kiriji`). |
| `kaiwa_cli anki` | KaiwaLens's AnkiConnect commands. |

The flags these replaced, such as `--tokenize` and `--update`, still work and say on the error output what they are now. They go once nothing calls them.

## The answers

Schema version 1. A field is absent, never null, when there is nothing to say. Fields are added within version 1 and never renamed or removed; a removal or a change of meaning is version 2, and this page will say what changed. Offsets count codepoints, not bytes, and an end is exclusive.

### The envelope

```json
{"v":1,"ok":true,"result":{"word":"読める","lemma":"読む","by_the_book":true,"headword":true}}
{"v":1,"ok":false,"error":{"code":"no_corpus","message":"No dictionaries at ...: kaiwa_cli dict fetch-corpus ..."}}
```

| Field | Type | Meaning |
|---|---|---|
| `v` | integer | the version of this shape, 1 |
| `id` | any | the request's `id`, when it had one |
| `ok` | boolean | whether this is an answer or the reason there is none |
| `result` | object | the verb's answer, below; when `ok` |
| `error` | object | `code` and `message`; when not `ok` |
| `code` | string | one of the codes under Errors |
| `message` | string | for a person: what went wrong and what to do |
| `licence` | object | `name`, `url` and `attribution`: the terms of the dictionary or sentence text the answer carries; with `lookup` and `examples` only |
| `name`, `url`, `attribution` | string | JMdict's (CC BY-SA 4.0, the Electronic Dictionary Research and Development Group) or Tatoeba's (CC BY 2.0 FR) |

### split

The words a reader sees, as KaiwaLens's overlay and reading strip show them (`Segmenter::words`, which asks the scan, `Stemmer.segment`). A word is a dictionary headword or a form of one; text no word takes is one unknown run between the words.

| Field | Type | Meaning |
|---|---|---|
| `words` | array | the line's words, end to end |
| `text` | string | the word as written |
| `start`, `end` | integer | where it is in the line |
| `base` | string | the dictionary form a click on it looks up: the word itself, or what it is a form of; absent when unknown |
| `known` | boolean | whether the dictionary has it, as itself or through a form |

### analyze

The line in UniDic's short units, on the path the analyser finds cheapest (`Grammar::Lemmatizer`, which KaiwaLens's grammar engine asks too).

| Field | Type | Meaning |
|---|---|---|
| `units` | array | the units, end to end |
| `readings` | array | with `--readings N`: the readings of the line within `N` of the cheapest, cheapest first; the first is `units` |
| `surface` | string | the text the unit covers |
| `start`, `end` | integer | where it is in the line |
| `lemma` | string | UniDic's lemma, in the dictionary's spelling where the engine knows it (する for 為る) |
| `reading` | string | the lemma's reading in katakana, as UniDic gives it; absent for a unit the dictionary lacks |
| `pos` | string | UniDic's first part-of-speech field: 動詞, 名詞, 助動詞 |
| `conjugation` | object | `type` and `form`, UniDic's; absent for a unit that does not conjugate |
| `type`, `form` | string | the conjugation class (下一段-バ行) and form (連用形-一般) |
| `known` | boolean | false for a unit the dictionary lacks |
| `cost` | integer | a reading's cost; lower is likelier |

### lemma

The dictionary form KaiwaLens's card leads with: the one the reference books give (`Stemmer.bookLemma`: 読める is 読む's potential), else the engine's best (`Stemmer.getBestPlainForm`).

| Field | Type | Meaning |
|---|---|---|
| `word` | string | the text asked |
| `lemma` | string | the dictionary form; absent when there is none |
| `by_the_book` | boolean | the books' reading named it, over a headword |
| `headword` | boolean | the word is a JMdict headword as written |

### explain

Every rule chain the grammar engine finds from the word back to a dictionary form (`Stemmer.explainChains`), the dictionary's answers first.

| Field | Type | Meaning |
|---|---|---|
| `word` | string | the text asked |
| `best` | string | the engine's own pick; absent when none |
| `chains` | array | the chains |
| `base` | string | the dictionary form a chain reaches |
| `rules` | array | the rule ids it strips, in order |
| `classes` | array | the classes the base may be: `v5`, `v1`, `vs`, `vk`, `vz`, `adj-i`, `adj-na` |
| `validated` | boolean | the dictionary has the base in one of them; absent without a corpus |
| `grammar` | object | what the chain carries |
| `tense`, `polarity`, `formality` | string | past or present, negative or positive, polite or plain |
| `voice` | string | passive, causative or potential, when the chain has one |

### grammar

The grammar patterns of the catalogue found in the span (`Constructions.find`, through `ConstructionFinder::find`).

| Field | Type | Meaning |
|---|---|---|
| `patterns` | array | the patterns, in the order of the text |
| `id` | string | the catalogue's id (obligation) |
| `name` | string | the pattern as a learner sees it named |
| `meaning` | string | what it means |
| `start`, `end` | integer | where the match is |
| `matched` | string | the text matched |

### conjugate

The word's conjugation table as the card shows it: the corpus's stored table for a headword, else one generated by the grammar engine (`Grammar::WordAnalyzer`). An inflected form gives the table of its dictionary form.

| Field | Type | Meaning |
|---|---|---|
| `word` | string | the dictionary form the table is of |
| `class` | string | as the card names it: Godan verb, Ichidan verb, Irregular verb, I-adjective, Na-adjective |
| `rows` | array | the forms, in the card's order |
| `label` | string | the form's name: plain past, te-form |
| `form` | string | the form |
| `stored` | boolean | the corpus held the table |

### lookup

The word's JMdict entries, as written first, then as read (`JmdictSearch::senses_by_id` and its neighbours). Every sense, whatever KaiwaLens's settings hide. On a corpus without sense numbers one sense holds every gloss. The answer carries JMdict's licence.

| Field | Type | Meaning |
|---|---|---|
| `entries` | array | the entries, at most `--limit` |
| `id` | integer | JMdict's entry id |
| `headwords` | array | the kanji forms |
| `readings` | array | the readings |
| `pos` | array | JMdict's parts of speech, in its words |
| `senses` | array | the senses, in JMdict's order |
| `glosses` | array | a sense's English glosses |
| `info` | array | JMdict's notes on a sense; absent when none |
| `common` | boolean | one of its forms is in JMdict's core vocabulary (ichi1, news1, spec1 or gai1) |

### examples

Tatoeba sentences that use the word in any form, then those that have it as written, as KaiwaLens's card finds them. The answer carries Tatoeba's licence.

| Field | Type | Meaning |
|---|---|---|
| `examples` | array | the sentences, at most `--limit` |
| `id` | integer | the Tatoeba sentence id |
| `text` | string | the Japanese sentence |
| `translation` | string | a linked English sentence; absent when there is none |
| `translation_id` | integer | its Tatoeba id; absent with the translation |

### Errors

| Code | When | The message names |
|---|---|---|
| `unknown_verb` | the request names no verb | the verbs |
| `bad_request` | the request is not a JSON object | its shape |
| `bad_text` | the text is not UTF-8, or a line is over 1 MiB | |
| `bad_option` | an option the verb does not have, or a bad value | the verb's options |
| `no_corpus` | the verb needs a corpus and none opens | `kaiwa_cli dict fetch-corpus` |
| `corpus_too_old` | the corpus has no engine tables, tables of another format, or tables of other dictionaries | the corpus to fetch |
| `missing_dictionary` | the corpus lacks the dictionary the verb reads | `kaiwa_cli dict update --dict` |
| `internal` | anything else | the log file |

## How this page is kept true

`tests/lua/test_cli_verbs.lua` runs every verb through the built program on known words, checks the answers, and records them in `tests/data/cli/`. `tools/check_engine_cli.py --schema` holds those recordings to the tables above: an answer field this page does not name fails it, so a new field reaches this page before a release. `tools/check_engine_doc.py --names` checks that every name in backticks here exists.
