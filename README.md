# KaiwaLens

**Read Japanese while you watch, play, and explore.**

KaiwaLens adds **augmented furigana** to Japanese on your screen: readings
above the original text, with optional word meanings below it. Choose kana,
Latin letters, or Cyrillic letters, and keep watching your video or playing
your game.

![Augmented furigana over Japanese video subtitles](docs/images/augmented-furigana-demo.jpg)

[Download for Windows](https://kaiwalens.org/) |
[Latest release](https://github.com/Pugnator/KaiwaLens/releases/latest) |
[Report a problem](https://github.com/Pugnator/KaiwaLens/issues)

Text recognition and dictionary lookups run on your computer. No account or
subscription is needed. Once the dictionaries are downloaded, you can read
offline; an online translator is optional.

## Try it in three steps

1. Install KaiwaLens and let it download its dictionaries.
2. Press **Ctrl + Alt + W** and select the Japanese subtitles you want to follow.
3. In **Settings → Reading strip**, choose **Show helpers at the original text**.
   Press **Ctrl + Alt + T** to adjust readings, meanings, colors, and placement.

For a single image, manga panel, or page, use **Ctrl + Alt + X** instead.

## Get it

| | Where | What you get |
|---|---|---|
| **Windows 10 and 11** | [kaiwalens.org](https://kaiwalens.org/) | An installer. It asks whether to install for you only, which needs no administrator, or for everyone on the computer. |
| **Linux** | [Development notes](docs/LINUX.md) | In development; no supported release is available yet. |
| **Mac** | [Build it from the source](docs/BUILDING.md#macos-a-developer-build) | KaiwaLens runs on a Mac, but there is no download yet: you build it yourself, and it does not update itself. |

**Windows may warn you.** The installer is not signed yet, so Windows can
say "Windows protected your PC". Choose **More info**, then **Run anyway**.
The download page shows the installer's SHA-256 if you want to check the file
first.

### The first start

1. KaiwaLens shows the licences of its dictionaries and asks you to accept
   them. They are made by volunteers, on their terms.
2. It downloads the dictionaries: about 280 MB, once. They take about 900 MB
   on disk. After that it works offline.
3. A short tour opens and walks you through reading a word on screen. You can
   take it again any time from **Settings → Show me around**.

KaiwaLens then sits in your system tray, or in the menu bar on a Mac, and
waits for a shortcut. On Windows it checks for its own updates and installs
them when you say yes.

## What you can do

### Read anything on screen

Press **Ctrl + Alt + X**, then drag a box around some Japanese.

The words appear over what you captured, each in its own box, in columns
where the text runs top to bottom. Point at a word and its card opens:

- the reading, and the dictionary form of a word that is conjugated, with
  the ending named;
- every meaning;
- the pitch accent, drawn over the word, with a note on what the shape
  means;
- each kanji in the word, with its stroke order drawn stroke by stroke;
- example sentences, with the words in them ready to point at;
- a **Hear it** button, if your computer has a Japanese voice;
- **Grammar**, which names the pattern a phrase belongs to, and **Related
  words**: the ones that sound the same, the opposite, and words of the
  same family.

Click a word to keep its card open, then press **Space** and
**Shift + Space** to walk through the words. **Esc** closes the card, and
**Esc** again clears the screen.

### Follow videos and games with augmented furigana

Press **Ctrl + Alt + W** and select the area containing Japanese text.
KaiwaLens watches it continuously and updates the readings as the text changes.

In **Settings → Reading strip**, choose **Show helpers at the original text**
to put readings directly above or below the subtitles. You can also use a
separate reading strip.

- Choose **kana**, **romaji**, or **kiriji** readings.
- Annotate **kanji only** or **kanji and kana**.
- Show a short dictionary meaning beneath each word.
- Hover over a word for more information and open its dictionary card.
- Press **Ctrl + Alt + T** for live font, color, and position adjustments.
- Press **Ctrl + Alt + S** to save the watched area with its helpers.

Press **Ctrl + Alt + W** again to stop. For games, use windowed or borderless
mode so the helpers can appear above the game. Dictionary meanings are word
hints; they may not match the sentence's intended meaning.

### Look a word up, or take a sentence apart

Press **Ctrl + Alt + D** to search the dictionary by word, by reading or by
meaning.

Press **Ctrl + Alt + G** to type in any form of a word and see what it is: its
part of speech, its dictionary form, its tense, polarity and politeness, and
a table of all its forms.

### Keep the words you meet

Every word you look up is remembered on your own disk. That history is what
colours the words under a video.

Any card has a **Save to Anki** button. Choose the deck and the note type once
in **Settings → Anki**, and each saved word becomes a card in Anki. KaiwaLens
can also show you your Anki decks and preview their cards. For this it needs
Anki running with the [AnkiConnect](https://foosoft.net/projects/anki-connect/)
add-on.

### Make it yours

- **More accurate word splitting and pitch accent.** An extra download of
  about 1 GB, from Settings. Without it words are still split and looked
  up; with it the split is better and every card shows its pitch accent.
- **Language.** The interface is in English. A Russian translation is there
  as a draft, until a fluent speaker has read it.
- **Theme.** Light or dark, in Settings.

## Shortcuts

| Press | And you get |
| ----- | ----------- |
| `Ctrl + Alt + X` | Read a part of the screen |
| `Ctrl + Alt + W` | Watch a part of the screen and follow it |
| `Ctrl + Alt + D` | Search the dictionary |
| `Ctrl + Alt + G` | Take a word apart |
| `Ctrl + Alt + T` | Tune augmented furigana while Watch is running |
| `Ctrl + Alt + S` | Save a Watch screenshot, including helpers |
| `Space`, `Shift + Space` | The next word, the previous word, with the card open |
| `Esc` | Close what is on screen |

On a Mac the same shortcuts are **Control + Option** and the letter.

To change them, edit the `hotkeys:` lines of `config.yml` (Settings shows
where it is) and start KaiwaLens again. If a shortcut is already used by
another program, KaiwaLens tells you so when it starts.

## Other platforms

Linux and macOS builds are available to developers. Windows is the supported
release today. See [Linux notes](docs/LINUX.md) and
[building on macOS](docs/BUILDING.md#macos-a-developer-build) if you want to help
test those platforms.

## Your data stays yours

Text recognition, dictionary lookup, and word history stay on your computer.
There is no account or tracking. If you configure an online translator, the
subtitle text is sent to that service.

KaiwaLens goes online for three things, each of them something you asked for:
the dictionary download, the check for a new version, and a translator, only
if you named one in Settings. Anki is reached on your own computer only.

What KaiwaLens stores is a settings file and a record of the words you have
looked up, both on your own disk. You can delete either.

## Where KaiwaLens keeps your files

**Settings → Where your files are** shows these folders, with a button that
opens the logs.

| | Windows | Linux | Mac |
|---|---|---|---|
| Settings (`config.yml`) | `%APPDATA%\KaiwaLens` | `~/.config/KaiwaLens` | `~/Library/Application Support/KaiwaLens` |
| Dictionaries and your words | `%LOCALAPPDATA%\KaiwaLens` | `~/.local/share/KaiwaLens` | `~/Library/Application Support/KaiwaLens` |
| Logs | `%LOCALAPPDATA%\KaiwaLens\logs` | `~/.local/state/KaiwaLens` | `~/Library/Logs/KaiwaLens` |
| Crash reports | `%LOCALAPPDATA%\KaiwaLens\crashdumps` | `~/.local/state/KaiwaLens/crashdumps` | `~/Library/Logs/DiagnosticReports` |
| Downloads | `%LOCALAPPDATA%\KaiwaLens\updates` | `~/.cache/KaiwaLens/updates` | `~/Library/Caches/KaiwaLens` |

The program itself never writes into its own folder. Each account on a shared
computer keeps its own dictionaries and words.

On Windows, an update from a version before 0.70 moves your files out of the
old install folder on the first start, and says so once. Uninstalling asks
whether to delete your files too; they are kept unless you say yes. On Linux,
removing the package leaves your files where they are.

## If something is wrong

- **The card says no dictionary entry was found.** The dictionaries may still
  be downloading, or the download was put off. The tray menu offers it again.
- **Nothing happens when I press the shortcut.** Another program may already
  use it. Change it in `config.yml`, as above.
- **The text came back wrong.** Try a tighter box around just the Japanese,
  or a larger box if the text is very small.
- **The box has no Japanese in it, says KaiwaLens.** English menus, scores
  and names in Latin letters are left alone on purpose.
- **KaiwaLens closed by itself.** It saved a crash report; Settings shows
  where. Attach it when you tell us.

Anything else, please [open an issue](https://github.com/Pugnator/KaiwaLens/issues)
and say what you saw. The logs folder, from Settings, has the details.

## What's new

See [RELEASE-NOTES.md](./RELEASE-NOTES.md). KaiwaLens shows you the same list
after it updates itself.

## Thanks

KaiwaLens is free and open source, and it is built on dictionaries that other
people spend their time maintaining:

- **JMdict / JMnedict** and **KANJIDIC** — the
  [Electronic Dictionary Research and Development Group](https://www.edrdg.org/),
  used under CC BY-SA 4.0.
- **KanjiVG** — Ulrich Apel, CC BY-SA 3.0.
- **Tatoeba** example sentences — CC BY 2.0 FR.
- **UniDic** — the National Institute for Japanese Language and Linguistics.
- **Japanese WordNet** — the National Institute of Information and
  Communications Technology.
- **PP-OCRv5** text recognition models — PaddlePaddle, Apache-2.0.
- **Noto Sans JP** and the **Noto** families in the fallback font — Google,
  SIL Open Font License 1.1.
- **FreeType** — portions of this software are copyright © 2026 The FreeType
  Project (www.freetype.org). All rights reserved.

Full terms are in [THIRD-PARTY-NOTICES.md](./THIRD-PARTY-NOTICES.md), and in
the application under **Settings → Licences**.

The word game that grew up beside KaiwaLens, Kotoba Battle, now lives in its
own repository: [github.com/Pugnator/KotobaBattle](https://github.com/Pugnator/KotobaBattle).

## Licence

MIT. Copyright © 2023-2026 Lavrentii Ivanov. See [LICENSE](./LICENSE).

---

**Building it yourself, or want to help?** Everything a developer needs is in
[docs/BUILDING.md](./docs/BUILDING.md), how the code is put together is in
[ARCHITECTURE.md](./ARCHITECTURE.md), and the rules for working in the
repository are in [AGENTS.md](./AGENTS.md). To use KaiwaLens's engine from
another program, `kaiwa_cli` answers in JSON:
[docs/ENGINE-CLI.md](./docs/ENGINE-CLI.md).
