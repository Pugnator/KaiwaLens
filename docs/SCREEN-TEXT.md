# Auto Text Tracking

What the mode reads, when, what stays on the machine, and how to look a
word up with it, on each desktop. Spec 067 built it; Lens Mode, which draws
over what it has read, is spec 068. The decisions and the measurements
behind both are in [screen_text_design_decisions.md](screen_text_design_decisions.md).

## What it does

With Auto Text Tracking on, KaiwaLens keeps the Japanese on your screen read
ahead of you. A word you ask about then answers at once, from what was read,
instead of waiting for a recognition first.

It is off until you turn it on, and nothing turns it on for you: not
starting KaiwaLens, not another mode.

| To | Do |
|---|---|
| Turn it on or off | `Ctrl+Alt+C`, or the tray menu's Auto Text Tracking item |
| Open a word's card | Hold `Shift` with the pointer on the word, or rest the pointer on it for half a second |
| Read a region at once | The capture, `Ctrl+Alt+X`: over text already read, its word boxes appear with no wait |
| See readings and words over the page | Hold `Alt` (Lens Mode) |

While it reads, a small badge with its name sits in the top-right corner of
the monitor being read, and the tray icon carries a green dot (on Windows
and Linux; on macOS the menu bar icon does not change yet, its tooltip says
the mode is on). When the badge is gone, nothing is being read.

## What it reads, and when

- **The monitor the pointer is on.** Move the pointer to another monitor and
  that one is read instead, the part under the pointer first; what was read
  of the other is forgotten.
- **Only what changed.** The first read covers the whole monitor, in bands,
  nearest the pointer first. After that only what changes is read again,
  once it has held still for a moment. A screen that does not change is not
  read at all.
- **Never KaiwaLens itself.** Its own windows (cards, word boxes, the strip,
  the badge, the lens) are left out of what is read.
- **Not Watch's band.** With Watch on as well, its band is Watch's: Auto Text
  Tracking does not read it, and a word looked up there answers from what
  Watch shows. Turning either one on or off leaves the other as it is.
- **Moving pictures are left alone.** A playing video is recognised as
  moving and not read over and over; only captions that hold still over it
  are read, and the video is read once more when it stops. For subtitles on
  a playing video, Watch is still the better tool.
- **Nothing while locked.** Locking the screen pauses it, and so does the
  screen saver where the desktop reports it (macOS, GNOME); everything is
  read again when you come back.

Open capture word boxes follow the page: when what is under them is read
again, they show what the screen holds now, and text that has gone from the
screen is not offered. An open word card stays as it is until you close it.

## Looking a word up

Hold the key (Shift by default; Settings, Shortcuts, "Key to hold over a
word") with the pointer on a word: its card opens. Resting the pointer on a
word without a key opens it too, after the time set beside Lens Mode in
Settings (500 ms by default; 0 turns it off).

If the word is on text that changed and has not been read again yet,
"Recognizing…" appears by the pointer, the place is read first, and the card
opens when the read lands. If nothing lands within three seconds, the
message goes and nothing opens.

The card is the same one a capture of the same place gives: the cache keeps
only the lines a capture would show (Japanese, confident enough, and not the
page's own printed furigana unless Settings asks for them).

## On each desktop

| Desktop | Holding the key | Lens Mode |
|---|---|---|
| Windows 10 and 11 | Works | Hold `Alt` |
| macOS (Apple Silicon) | Works, with no extra permission | Hold `Option` |
| Linux, X11 | Works | Hold `Alt` |
| Linux, GNOME on Wayland | Not possible: the desktop does not tell KaiwaLens a key is held. Press `Ctrl+Alt+Z` with the pointer on a word instead; where the desktop does not say where the pointer is either, press it and then click the word | `Ctrl+Alt+L` shows the lens, again hides it |

Settings says the same on a desktop where a held key cannot be read.

Screen access is asked for as for a capture: on macOS, Screen Recording in
System Settings; on Wayland, the desktop's sharing dialog, once. If it is
refused, the mode stays off and says what to do.

## What stays on the machine

What is read stays in memory, on your machine, and is sent nowhere:

- the screen's pictures and their text are never written to disk;
- the log (`log.txt`) holds where and how long the mode read, never what it
  read, at any log level;
- turning the mode off forgets everything it read at once.

A word you look up is your lookup, as with a capture: the card's lookup
history keeps the word and the line it came from, and the log names the
word the card analyses. Nothing else of the page is kept.

## For testers

The log's lines from the mode begin with `[screen text]`:

- `on`, `off, everything forgotten`, `paused: the session is locked`,
  `resuming: reading everything again`;
- `read #N <reason> (x,y WxH) after N ms` and `read #N kept: N line(s), N ms,
  det cpu|gpu rec cpu|gpu`, or `dropped: the screen changed under it`;
- `last minute: N frame(s), N tile(s) changed, N read(s), N dropped, N ms
  reading`, once a minute: a still screen shows no reads;
- `lookup at a point: ...` and `lookup given up: ...` for the held key.

The settings, all in `settings.yml`:

| Setting | Default | |
|---|---|---|
| `hotkeys.screen_text` | `Ctrl+Alt+C` | turns the mode on and off |
| `hotkeys.screen_text_lookup` | `Shift` | the key held over a word |
| `hotkeys.screen_text_lookup_wayland` | `Ctrl+Alt+Z` | the lookup where a held key cannot be read |
| `hotkeys.screen_text_lens` | `Alt` | Lens Mode's key |
| `hotkeys.screen_text_lens_wayland` | `Ctrl+Alt+L` | Lens Mode where a held key cannot be read |
| `ocr.screen_text.interval_ms` | `100` | the shortest time between frames looked at |
| `ocr.screen_text.hover_ms` | `500` | the rest that opens a card with no key; 0 turns it off |
| `ocr.hide_printed_furigana` | `true` | leave the page's own furigana out, as a capture does |

Known limits, each in the decision log: captions over a playing video are
found less often than Watch finds them (004); on a still GNOME Wayland screen
the app holds about 6% of a core, not yet the goal of under 2% (handoff
findings-linux); macOS reads its frames at the display's own pixels, while a
one-off capture there reads one pixel per point (findings-macos).
