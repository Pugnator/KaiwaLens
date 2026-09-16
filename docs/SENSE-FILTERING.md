# Which senses a learner should be shown

A JMdict entry is a list of **senses**, and they are not equal. 猫 means "cat"
in sense 1 and something a learner did not ask to read in sense 6. 息子 means
"son", and also a slang term for the male anatomy. あれ means "that", and also
menstruation. Every one of those is correct lexicography and none of them is
what somebody studying for N4 wants on screen.

This document is the inventory and the policy: what the corpus records, which
groups the settings expose, and what is hidden unless asked for.

## Why it could not be done before

Two facts had to exist first, and neither did.

1. **Glosses had no sense.** `GLOSS` rows carried `entry_id` and nothing else,
   so "the meaning of this word" could only ever mean "some gloss of this
   entry". `gloss_by_id` sorted them alphabetically, so 猫 led with the slang
   sense purely because *b* precedes *c* (fixed in `c75242e`).
2. **Tags had no sense either.** `MISC` rows were `(entry_id, misc)`. The most
   that could be known was "this word has a slang sense somewhere" - never
   which one - so the only available filter was to drop the whole word, 猫
   and "cat" together.

`sense_no` on `GLOSS`, `SenseElement` and `MISC` fixes both. It is assigned
while parsing, so a gloss, a tag and an antonym nested in the same `<sense>`
agree by construction. Its absolute value is meaningless; only the agreement
matters.

**This needs a corpus rebuild.** A corpus compiled before the column exists
has no sense numbers, and the code degrades to exactly today's behaviour -
nothing is hidden, because nothing can be identified.

## What the corpus actually contains

Measured on the shipped corpus, 2026-09-11.

- `MISC.misc` - 52 distinct values, 45,000-odd rows
- `SenseElement.dial` - 14 dialects (a row may carry several, newline-joined)
- `SenseElement.field` - 247 technical domains (physics, mahjong, Buddhism…)

The full tag list, by frequency, grouped the way the settings group them.

### Register — hidden by default

| group | JMdict tags | senses |
|---|---|---|
| `offensive` | vulgar expression or word (238), derogatory (475), sensitive (193) | 906 |
| `slang` | slang (1405), Internet slang (402), manga slang (40) | 1847 |
| `colloquial` | colloquial (2499), familiar language (176) | 2675 |

### Currency — hidden by default

| group | JMdict tags | senses |
|---|---|---|
| `obsolete` | archaic (3790), obsolete term (736), dated term (626), historical term (2931) | 8083 |
| `rare` | rare term (3148) | 3148 |

### Regional — hidden by default

| group | source | senses |
|---|---|---|
| `dialect` | `SenseElement.dial`: Kansai-ben (287), Ryuukyuu-ben (67), Osaka-ben (64), Kantou-ben (42), Kyoto-ben (27), Hokkaido-ben (21), Kyuushuu-ben (20), Touhoku-ben (15), Brazilian (14), Tosa-ben (8), Tsugaru-ben (4), Nagano-ben (1) | ~570 |

### Proper nouns — hidden by default

| group | JMdict tags | senses |
|---|---|---|
| `names` | organization name (3914), work of art/literature/music (1216), company name (1116), product name (614), service (172), character (148), family or surname (103), place name (81), event (74), full name of a person (37), fiction (25), quotation (25), deity (25), mythology (14), legend (14), given name (13), object (10), unclassified name (9), ship name (8), document (7), creature (6), religion (4), group (4) | 7639 |

### Style — **shown** by default

These are ordinary Japanese a learner needs. They are listed so they can be
hidden by someone who wants only plain register.

| group | JMdict tags | senses |
|---|---|---|
| `honorific` | honorific/respectful sonkeigo (747), polite teineigo (441), humble kenjougo (286) | 1474 |
| `formal` | formal or literary term (737), poetical term (193) | 930 |
| `jocular` | jocular/humorous (232), euphemistic (69) | 301 |
| `gendered` | female term or language (129), male term or language (84) | 213 |
| `childish` | children's language (159) | 159 |

### Never filtered

These describe how a word is written or built, not who should see it, and
hiding them would remove ordinary vocabulary:

`word usually written using kana alone` (11771), `abbreviation` (4649),
`onomatopoeic or mimetic word` (2180), `yojijukugo` (1913),
`idiomatic expression` (1483), `proverb` (957).

## The setting

`basic_settings.yml`, and therefore per-install:

```yaml
dictionary:
  senses:
    # Senses carrying any of these are not shown - not in the OCR popup, not
    # in the games, not in the web app. Delete a line to see that group.
    hide:
      - offensive
      - slang
      - colloquial
      - obsolete
      - rare
      - dialect
      - names
    # Also available, shown by default:
    #   honorific  formal  jocular  gendered  childish
```

Group names, not JMdict entity codes. `vulg`, `sl` and `net-sl` are the
lexicographer's vocabulary; a learner turning this off in a settings screen
should read "offensive" and "slang".

### A word whose senses are all hidden

Nothing is dropped to zero. If filtering would leave a word with no meaning at
all, the unfiltered list is used instead: a dictionary entry that displays
nothing is worse than one displaying a sense the reader would have skipped.
The word is still *eligible* - what changes is which gloss is shown first.

### A note on `colloquial`

It is in the default hide list because it was asked for, but it is the one
entry there worth arguing about. 2,675 senses is a great deal of perfectly
ordinary spoken Japanese - the register most learners are weakest in and most
want. `offensive`, `slang`, `obsolete` and `names` remove things a learner
would not want; `colloquial` removes things they may simply not have met yet.
Worth revisiting once it can be seen in use.

## Scope of the change

- `sense_no` on `GLOSS`, `SenseElement`, `MISC` — schema and compiler.
- Tag → group mapping, one table, in `nihongo/sense_tags.{hpp,cc}`.
- `gloss_by_id` filters hidden senses, so every consumer inherits it: the OCR
  popup, eight sites in Kotoba Battle, the Lua binding, the web app.
- Graceful no-op on a corpus without `sense_no`.

## Still open

- **Entry selection among homographs.** Separate from sense filtering and not
  solved by it. 彼 resolves to three entries — あれ (1000580), かれ (1483070),
  かの (2845746) — and `id_by_kanji().front()` takes the lowest id, so 彼 is
  read あれ and glossed "that; down there…" instead of かれ, "he". JMdict marks
  the あれ entry's 彼 form as a *rarely used kanji form* with no priority,
  while かれ carries `ichi1`; that is the signal a chooser should use.
- **`field`** (247 technical domains) is not grouped. A "no jargon" filter is
  plausible but 247 values need their own pass.
