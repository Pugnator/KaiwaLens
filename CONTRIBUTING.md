# Contributing to KaiwaLens

Thank you for looking. KaiwaLens adds readings and meanings over the Japanese on
your screen. It is built by one person, so a small, clear contribution is easier to
accept than a large one.

## Ways to help

- **Report a bug.** Use the issue forms; they ask for what is needed to reproduce it.
- **Report text that is read wrongly.** A cropped screenshot of the line, with what
  it should say, is the most useful thing a user can send. There is a form for it.
- **Report a wrong reading, meaning or grammar note.** Name the word, what is shown,
  what it should be, and where you checked (a dictionary entry, a book and page).
  Cite the source; do not paste its text.
- **Translate the interface.** Languages live in `src/kaiwa_app/lang/<code>/`.
  `python tools/check_lang.py` says what is missing or out of date. A language is
  offered to users only after a fluent speaker has reviewed it, so a translation
  needs a reviewer.
- **Fix something.** Start with an issue for anything larger than a few lines, so
  that the direction is agreed before you spend the time.

## Building and testing

[`docs/BUILDING.md`](docs/BUILDING.md) has the prerequisites and the commands for
Windows, Linux and macOS. In short: Windows with MSVC is the main target, Ubuntu
26.04 is experimental, and macOS is a developer build only.

The full test suites are slow and run before each release, not on every change.
For a change, build, run the checks below, and run the test you wrote for it by
name. `python scripts/run_integration_tests.py` runs everything, with options for
a subset (see `docs/BUILDING.md`).

## The rules that shape where code goes

These are written down in [`AGENTS.md`](AGENTS.md) and
[`docs/CONSTITUTION.md`](docs/CONSTITUTION.md); the short version:

- **Everything that says how Japanese works lives in Lua**, under
  `src/kaiwa_core/lua/`: deinflection, inflection, grammar patterns, the names of
  forms. C++ transports, ranks by dictionary data and displays. A new form or
  pattern is a Lua entry with a test case, never a C++ branch.
- **Anything specific to one operating system lives under `src/kaiwa_platform/`.**
  CI fails a change that puts it elsewhere.
- **Every non-trivial function carries `RECORD_CALL()`**, which feeds the timing
  record. `python tools/record_call.py --write` adds it.
- **Interface text goes through the language files**, never a literal in C++, and
  follows [`docs/UI-WRITING.md`](docs/UI-WRITING.md): the bare fact, no filler.
- **Use sized integer types** (`int32_t`, `uint64_t`, `size_t`), never `int`,
  `long` or `unsigned`. Headers are `.hh`, sources `.cc`.
- **Format with clang-format**, the version the CI pins
  ([`docs/CODE-STYLE.md`](docs/CODE-STYLE.md) and
  `.github/workflows/format_check.yml`); its output changes between major versions.

## Before you open a pull request

The **Format Check** workflow runs these on every push. Run them yourself first:

```text
clang-format -i <the files you changed>
python tools/record_call.py --check
python tools/check_lang.py
python tools/check_platform_boundary.py
python tools/check_contrast.py
```

`.github/workflows/format_check.yml` lists every gate and the exact command. Then:

- **Add a test** for what you changed, and say which one. A bug fix comes with the
  case that failed.
- **Keep it small.** One change, one pull request.
- **Say what changed and why** in the pull request, in your own words. If a user
  can see the change, add a line to `RELEASE-NOTES.md` in plain language.

## Commit messages

- A subject of **at most 71 characters** that says what the commit does
  ("Drop the speech helper process; run the recognizer in the app"), not
  "fix", "wip" or "update".
- Spell and punctuate it as you would a sentence.
- A body, when the reason is not obvious from the change: why, not what.

## What must not be committed

- **No book text, and no pages or scans of books.** The reference books are not
  in this repository and must not enter it. The grammar corpus holds facts with
  citations, not passages.
- **No dictionary data or recordings** unless their licence is recorded in
  `THIRD-PARTY-NOTICES.md`.
- **No secrets, tokens or personal files.** `.gitleaks.toml` lists the few
  harmless things a scan finds; do not add a real secret to it.

## Licence

KaiwaLens is released under the MIT licence (see [`LICENSE`](LICENSE)). By sending a
contribution you agree that it is released under the same licence. The dictionary
and language data it downloads has its own licences, in
[`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md).

## Conduct and security

Everyone taking part is expected to follow the
[code of conduct](CODE_OF_CONDUCT.md). Security problems are reported privately,
as [`SECURITY.md`](SECURITY.md) describes.
