# Translating the interface

KaiwaLens shows its interface in English and in any language someone has
translated it into. This page is for that someone. It covers where the words
live, the three commands you need, and what has to happen before a
translation reaches learners.

Only the interface is translated. Dictionary meanings, example sentences and
release notes stay in English, and Kotoba Battle's screens are English only.

## Where the words live

```
src/kaiwa_app/lang/en/_language.lang    English's name, plural rule and terms table
src/kaiwa_app/lang/en/<area>.lang       English phrases, one file per screen area
src/kaiwa_app/lang/ru/...               the same files, in Russian
```

The areas are `common`, `setup`, `settings`, `card`, `dictionary`, `anki`,
`grammar`, `update`, `welcome`, `watch`, `capture`, `tray`, `hotkeys`, `tour`
and `practice`. Each is one screen or one family of messages. Different people
can translate different areas.

A phrase is a key and its text. Every key in `card.lang` begins with `card.`:

```
card.no_examples = No examples yet.
```

Files are UTF-8. A new directory is compiled in by the next build, with no
code change. The full grammar is in
`specs/024-ui-localization/contracts/lang-file.md`.

## Starting a language

1. Create `lang/<code>/_language.lang`. The code is the lowercase language
   tag (`uk`, `pl`, `de`):

   ```
   language = Українська
   plural = ru

   # == Terms ==
   # concept | use | never
   # reading text off the screen | розпізнати текст | OCR
   # == End terms ==
   ```

   `language` is the language's name in itself; the Settings list shows it.
   `plural` is the rule its counts follow: `en` (one, other) or `ru` (one,
   few, many). A language needing another rule needs a small code change in
   `lang_table.cc` and `tools/check_lang.py`. Ask for it.

2. Run `python tools/check_lang.py --sync <code>`. It writes every area file,
   with each English phrase as a `# en:` line and a commented-out stub under
   it:

   ```
   # en: No examples yet.
   # card.no_examples =
   ```

3. Translate by uncommenting a stub and writing after the `=`. A phrase you
   have not translated yet shows in English, so a half-done file works.

## The three commands

| Command | What it tells you |
|---|---|
| `check_lang.py --status` | each language: released, or a draft and why (missing, stale, unreviewed) |
| `check_lang.py --sync <code>` | adds stubs for English phrases your files do not have yet; never touches a translation |
| `check_lang.py --review <code>` | per area: reviewed or not, what is missing, and each stale phrase's old and new English |

`check_lang.py` with no options runs every check, as the build does.

## `# en:` lines and staleness

The `# en:` line above a translation is the English it was translated from.
When the English changes, the translation is **stale**. It is still shown,
since an old translation usually beats English, but the language becomes a
draft until someone updates it. `--review` prints the old English beside the
new. Once the translation matches the new English, copy the new text into the
`# en:` line. `--sync` writes these lines, so you never type them from
scratch.

## The terms table

Each language names its terms once, in `_language.lang`: which word it uses
for each concept, and which words never appear on screen. For example, "OCR"
and "корпус" appear in no Russian phrase. The build fails any phrase that
uses a word from the `never` column. Read your language's table before you
start, and add to it when you choose a term.

The house rules for English are in `docs/UI-WRITING.md`. The same rules apply
in every language: say what happened and what to do, in the reader's words,
and no more.

## Placeholders and plurals

A value the program supplies is a name in braces. Keep every name, and move
it wherever your language's word order wants it:

```
# en: No results for “{query}”.
dictionary.status.no_results = По запросу «{query}» ничего не найдено.
```

- `{count}`, `{index}`, `{date}`, `{name}`, `{names}`, `{version}`: numbers,
  dates and names, already written your language's way.
- `{shortcut}` and `{key:hotkeys.capture}`: a keyboard shortcut, filled in
  from the learner's own settings. Never write a shortcut yourself.
- `{detail}`: an error from Windows or a library, left in English. Your
  phrase says what happened, and `{detail}` follows it.

A phrase with a count has one line per form of your plural rule. English
needs two forms, Russian three:

```
# en: Looked up once, since {date}. | Looked up {count} times since {date}.
card.lookups[one] = Вы искали это слово {count} раз с {date}.
card.lookups[few] = Вы искали это слово {count} раза с {date}.
card.lookups[many] = Вы искали это слово {count} раз с {date}.
```

`one` covers 1, 21, 31…, `few` covers 2–4, 22–24…, and `many` covers the
rest, including 11–14. Write `{count}` in every form, even `one`.

Quotation marks, brackets and numbering belong to the phrase, so use your
language's own. `\n` starts a new line. `\s` is a space at the start or end
of a phrase, where it would otherwise be trimmed.

## Reading a draft in context

A draft is offered only in debug builds, in the UI test host, or with this
line in `config.yml`:

```
ui:
  show_draft_languages: true
```

Then choose it under Settings > Language, where it is marked "(draft)". The
interface switches at once. Check that nothing is cut off; a translation
that does not fit is a layout bug to report, never a reason to shorten the
translation.

`kotoba_ui_tests --language <code>` runs the interface tests in your
language. Any label they report as clipped is such a bug.

## Review, and release

A language reaches learners only when all of this is true:

- every English phrase has a translation;
- no translation is stale;
- every area file has been reviewed;
- the build check finds nothing wrong.

Until then it is a draft, and release builds do not offer it. Windows' own
language never chooses a draft, even when drafts are shown.

Reviewing is reading. A fluent speaker reads one area file in full, ideally
on screen as well as in the file, fixes what reads badly, and adds a line at
the top of the file:

```
reviewed = Your Name, 2026-10-01
```

Machine-translated text is never marked reviewed. If the English changes
later, the language drops back to a draft until the stale phrases are
updated, and they are re-reviewed with the rest of their area.

## When the character check fails

The build checks that the bundled font can draw every character of every
translation:

```
check_lang: FAIL characters src/kaiwa_app/lang/uk/common.lang:10 common.error U+0404 (Є) is in no loaded font
```

The font covers Japanese, English, Russian and German. Ukrainian, Polish and
most other languages need a second font merged into it (research R12). That
is a code change. Open an issue naming the language, and keep translating
meanwhile: the draft works, except that the missing letters do not show.
