[![Linux CI](https://github.com/Pugnator/KaiwaLens/actions/workflows/linux_build.yml/badge.svg)](https://github.com/Pugnator/KaiwaLens/actions/workflows/linux_build.yml)
[![Windows CI](https://github.com/Pugnator/KaiwaLens/actions/workflows/windows_build.yml/badge.svg)](https://github.com/Pugnator/KaiwaLens/actions/workflows/windows_build.yml)

# KaiwaLens

**Read the Japanese on your screen.**

Point KaiwaLens at any part of your screen and it reads the Japanese there,
splits it into words, and shows you the reading and meaning of each one. It
works on anything you can see: a game, a manga page, a PDF, a video, a website
that will not let you select text.

It runs on your computer. No account, no subscription, nothing sent anywhere.

![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-blue) ![Offline](https://img.shields.io/badge/works-offline-brightgreen) ![MIT](https://img.shields.io/badge/licence-MIT-lightgrey)

---

## Install

1. Download the installer from [kaiwalens.org](https://kaiwalens.org/downloads/)
   or from [Releases](https://github.com/Pugnator/KaiwaLens/releases).
2. Run it. It asks whether to install for you only, which needs no
   administrator, or for everyone on the computer.
3. On first launch KaiwaLens downloads its dictionaries: about 280 MB, a few
   minutes, once. They take about 900 MB on disk when unpacked.

KaiwaLens then sits in your system tray and waits for a shortcut. It checks for
its own updates and installs them when you say yes.

**Windows 10 and 11.** There is no macOS version. On Linux you get the
command-line tool, not the screen reader.

## First time

A short tour opens by itself and shows you the first thing below: reading a
word on screen. You can reopen it any time from **Settings → Getting started**.

## What you can do

### Read anything on screen

Press **Ctrl + Alt + X**, then drag a box around some Japanese.

The words appear on top of what you captured. Point at one to see its reading,
its meaning, example sentences, and how it is written stroke by stroke.

### Follow along with a video

Press **Ctrl + Alt + W** and drag a box around the subtitles.

KaiwaLens rereads that box whenever it changes and shows one line underneath:
the sentence word by word, with the reading above each word. Words are coloured
by how often you have looked them up, so the ones you keep forgetting stand
out. Your video keeps playing and keeps focus.

### Look a word up

Press **Ctrl + Alt + S** to search the dictionary by word, reading or meaning.

Press **Ctrl + Alt + G** to take a sentence apart and see what each piece is
doing.

### Keep the words you meet

Every word you look up is remembered. That history is what colours the words on
the subtitle line, and you can send any of them to Anki.

## Shortcuts

| Press | And you get |
| ----- | ----------- |
| `Ctrl + Alt + X` | Read a part of the screen |
| `Ctrl + Alt + W` | Watch a part of the screen and follow it |
| `Ctrl + Alt + S` | Search the dictionary |
| `Ctrl + Alt + G` | Take a sentence apart |
| `Esc` | Close what is on screen |

You can change these in Settings.

## Anki

KaiwaLens can send words to Anki and read your decks back. It needs the
[AnkiConnect](https://foosoft.net/projects/anki-connect/) add-on and Anki
running.

## Your data stays yours

Everything runs on your computer: the dictionaries, the text recognition, the
word history. Nothing is uploaded, there is no account, and there is no
tracking of any kind.

What KaiwaLens stores is a settings file and a record of the words you have
looked up, both on your own disk. You can delete either.

## Where KaiwaLens keeps your files

Settings, under *Where your files are*, shows these folders, with a button that
opens the logs.

| | Windows | Linux |
|---|---|---|
| Settings (`config.yml`) | `%APPDATA%\KaiwaLens` | `~/.config/KaiwaLens` |
| Dictionaries and your words | `%LOCALAPPDATA%\KaiwaLens` | `~/.local/share/KaiwaLens` |
| Logs | `%LOCALAPPDATA%\KaiwaLens\logs` | `~/.local/state/KaiwaLens` |
| Crash reports | `%LOCALAPPDATA%\KaiwaLens\crashdumps` | the system's own |
| Downloaded updates | `%LOCALAPPDATA%\KaiwaLens\updates` | `~/.cache/KaiwaLens/updates` |

On Linux, the `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME` and
`XDG_CACHE_HOME` variables move these as usual.

The program itself is in `%LOCALAPPDATA%\Programs\KaiwaLens` when it is
installed for you, or in `Program Files` when it is installed for everyone. It
writes nothing there. Each account keeps its own data, even when KaiwaLens is
installed for everyone.

An update from a version before 0.70 moves your files out of the old install
folder on the first start, and says so once. Uninstalling asks whether to
delete your files too; they are kept unless you say yes.

## If something is wrong

- **The card says nothing was found.** The dictionaries may still be
  downloading. Check Settings.
- **Nothing happens when I press the shortcut.** Another program may already
  use it. Change it in Settings.
- **The text came back wrong.** Try a tighter box around just the Japanese, or
  a larger region if the text is very small.

Anything else, please [open an issue](https://github.com/Pugnator/KaiwaLens/issues).

## What's new

See [RELEASE-NOTES.md](./RELEASE-NOTES.md). KaiwaLens also shows you the same
list after it updates itself.

---

## Also in this repository: Kotoba Battle

A word-game app with its own installer. It is a side project rather than the
main event, and it is where new ideas get tried before they earn a place in
the reader. KaiwaLens does not open it.

It has twelve games built from the same dictionary, a daily challenge, and a
daily set of new words to learn at the level you pick. It can draw its words
from your Anki decks.

You can ignore it entirely. Nothing in KaiwaLens depends on it.

---

## Thanks

KaiwaLens is free and open source, and it is built on dictionaries that other
people spend their time maintaining:

- **JMdict / JMnedict** and **KANJIDIC** — the
  [Electronic Dictionary Research and Development Group](https://www.edrdg.org/),
  used under CC BY-SA 4.0.
- **KanjiVG** — Ulrich Apel, CC BY-SA 3.0.
- **Tatoeba** example sentences — CC BY 2.0 FR.
- **UniDic** — the National Institute for Japanese Language and Linguistics.
- **Noto Sans JP** and the **Noto** families in the fallback font — Google, SIL Open Font License 1.1.
- **FreeType** — portions of this software are copyright © 2026 The FreeType Project (www.freetype.org). All rights reserved.

Full terms are in [THIRD-PARTY-NOTICES.md](./THIRD-PARTY-NOTICES.md), and in
the application under **Settings → Licences**.

## Licence

MIT. Copyright © 2023-2026 Lavrentii Ivanov. See [LICENSE](./LICENSE).

---

**Building it yourself?** Everything a developer needs is in
[docs/BUILDING.md](./docs/BUILDING.md), and how the code is put together is in
[ARCHITECTURE.md](./ARCHITECTURE.md).
