# What's new in KaiwaLens

This file is the changelog and it is also what the application shows you
after an update. There is one copy so the two cannot disagree.

**Format, because a parser reads it too.** `## <version>` starts a release and
everything after the version on that line is its headline. Lines starting
`- ` are the changes, and an indented line under one continues it. Anything
else here is for people, and is ignored.

Releases are listed newest first. An entry above the version you are running
is not shown to you — the notes travel with the source and can be ahead of an
installed build, and promising a feature that is not in your copy would be a
lie.

Write for the person reading it: what they can now do, in their words. The
same plain rules as the interface's apply to every line, because these lines
end up on screen.

---

## 0.93.12 - Tidier installer and Watch screenshots

- The Watch screenshot message disappears after a few seconds instead of staying on screen.
- The installer carries only the libraries the program uses.

## 0.93.11 - Updates read version numbers correctly

- Checking for updates orders versions the right way, ready for release candidates and 1.0.
- Builds made for testing are never offered an update.

## 0.93.10 - Auto Text Tracking and Lens Mode settle in

- Auto Text Tracking leaves a playing video and its controls to Watch.
- The tray icon shows when Auto Text Tracking is on.
- A card opened by hovering no longer takes the keyboard from the page, and closes when you move away.
- Text behind a card you closed is read again.
- Lens Mode's readings stay clear of the kanji they sit over.
- Hear's selection preview shows only the lines Hear will show.

## 0.93.9 - Watch and Hear keep up better

- Watch finds subtitles again after they move, and stops retrying sooner on a blank screen.
- Hear finishes each line sooner, and sounds cleaner from devices that need converting.
- Stopping text recognition takes effect at once.
- Choosing CPU or GPU for text recognition finishes faster.

## 0.93.8 - Hear can download its speech model

- Download the speech model when you first start Hear. The Windows installer now includes the download information for both CPU and GPU models.

## 0.93.7 - Word cards are easier to use

- Watch's word preview stays open as you move to Open word card, and its button stays in place.
- Click outside a word card to close it in Auto Text Tracking, Watch, and Hear, including cards opened with Shift.
- Open another word card after closing one by clicking away.
- Windows includes GPU support for reading text. Choose CPU or GPU in Text recognition settings; GPU remains experimental.

## 0.93.5 - Watch and Hear can work together

- Run Watch and Hear at the same time, each with its own area and tuning tab.
- Hear's transcript is no longer fed back into Watch as if it were a subtitle.
- The combined Watch + Hear tuning window and screen-capture behavior are clearer.

## 0.93.4 - Hear can use the graphics card, and keeps its line steady

- Hear can recognize speech with the graphics card. Choose it in Settings under Hear; Auto uses it once its model is downloaded.
- Hear no longer goes blank while it revises the start of a sentence, and long talk streams line by line again.
- Watch: the note about a hearing problem goes away once you choose the right area.

## 0.93.3 - Lens Mode: see the page read, in place

- Lens Mode: with Auto Text Tracking on, hold Alt to see readings over the kanji and where each word begins and ends, drawn over the page itself. Release Alt and the page is as it was.
- Choose what the lens shows (readings, word boundaries, colours for words you know, grammar patterns) in Settings or from the tray.
- Rest the pointer on a word for a moment and its card opens, no key needed. Shift still opens it at once.

## 0.93.2 - Text reading no longer stalls on a slow graphics card

- Where the graphics card is slow, such as over a remote desktop, reading text no longer takes half a minute. The processor and the card both read, and the first answer is used.

## 0.93.1 - Auto Text Tracking, and small text read better

- Auto Text Tracking keeps the text under your pointer read ahead. Hold Shift over a word and its card opens at once. Turn it on from the tray.
- Small text reads better: furigana, and large subtitles.
- Subtitle readings stay still: their size and position no longer wobble while a line is on screen.

## 0.91.12 - Read the text with the graphics card

- Settings can read the text with the GPU. Large pages are read faster; small subtitles can be faster on the CPU, which stays the default.

## 0.91.11 - A smaller installer

- The installer is a quarter of the size again: Hear downloads its speech model the first time you use it.
- Settings offers the GPU for reading text only where KaiwaLens can use it.

## 0.91.10 - Readings stay while you look up a word

- In Watch, the readings stay on screen while a word card is open, and Watch goes on behind the card.
- The Esc that closes a word card no longer hides the readings too.
- Hear it reads words aloud again.
- Watch uses less of the processor.
- The programs say KaiwaLens, in English, in their file properties.

## 0.91.9 - Faster readings, calmer Hear

- Watch shows readings sooner: new subtitles are read at first sight and the screen is checked four times a second.
- Readings keep the size you chose in every subtitle, instead of shrinking when one reading is long.
- Esc hides the readings in Watch; Watch goes on and shows the next subtitle.
- Hear subtitles fade after a few seconds of silence. A key press or a click keeps them on screen; Esc clears them and Hear goes on.
- In Hear, pointing at another word changes the open word card.

## 0.91.8 - A safer speech model download

- The speech model download checks the free disk space first and says so when there is not enough.
- A download that loses its connection carries on from where it stopped.
- The reading strip in Watch stays on top of full-screen video.

## 0.91.7 - Hotkeys you can change, calmer Hear subtitles

- Settings has a Hotkeys tab: choose the keys for each shortcut, apply, and restart KaiwaLens.
- Hear subtitles have no background, a thin outline, and a colour of your choice.
- Hear fills the area, then clears and starts again; text stays until then.
- Hear shows only the words the speech engine is sure of, and three dots while it loads.
- Hear subtitles stay on top of full-screen video.
- The word card closes with Escape over full-screen video.

## 0.91.6 - Escape closes every word card

- Escape closes a word card opened by pointing at a subtitle in Watch or
  Hear, even while the video has the keyboard.
- The installation includes the licence texts of the programs it contains.

## 0.91.5 - Hear runs inside KaiwaLens

- Hear no longer starts a separate program. The speech model loads inside
  KaiwaLens, while you choose the area.
- The installation is smaller.

## 0.91.4 - The word card from Hear closes cleanly

- Escape closes a word card opened from Hear's subtitles, even while the
  video has the keyboard.
- Closing the card no longer leaves a black window behind.

## 0.91.3 - Faster reading of the screen

- Reading text from the screen is about a third faster, with the same
  results.
- The window that asks to download the speech model is as big as its
  text, not the whole screen, and Not now closes it.

## 0.91.2 - Hear gets its speech model

- The first time you press Ctrl+Alt+H, KaiwaLens asks to download the
  speech model (about 160 MB), shows the progress, and starts Hear when it
  is ready. The sound is recognised on your computer and never leaves it.
- Settings shows whether the speech model is downloaded, with a button to
  get it.
- Hear uses about a third of the processor it did, with the same delay.

## 0.91.1 - Watch hears

- Watch can listen to what a video says and show it as Japanese
  subtitles while the sentence is spoken, with unfinished words fainter.
- On Windows it listens to one application, so other sounds stay out.
- Choose the area to read aloud on screen: a preview of kana shows how
  much text will fit.

## 0.90.2 - Watch stays on

- Watch stays on until you press Ctrl+Alt+W again. Escape, closing a
  word card, or closing Settings or the dictionary no longer stops it.
- While Watch is on, the screen capture shortcut does nothing.
- Meanings under words keep the size you chose. A long meaning continues
  on a second line instead of shrinking.

## 0.90.1 - Helpers in screen recordings

- Reading helpers can now appear in screen recordings: turn on Include
  helpers in screen recordings in Settings. In OBS, use Display Capture
  to record the video and its helpers together.
- Settings lists each dictionary with whether it is installed and when
  it was updated. Romanization is now called Transliteration.
- The grammar window no longer cuts off its explanations.
- KaiwaLens is now built with Microsoft's own compiler. If anything
  behaves differently from 0.90.0, please tell us.

## 0.90.0 - Watch subtitles with reading helpers

- Watch a selected area continuously while a video or game is playing.
  Reading helpers appear beside the original text without taking focus.
- Choose kana, Latin letters, or Cyrillic letters, for kanji alone or
  kanji and kana. Optional meanings show one concise sense per word,
  leaving grammatical particles out.
- Helpers stay steady when text detection shifts, skip isolated text
  mistakes, and disappear when the next reading finds no subtitle.
- Hover a word for its reading and meaning, then open its dictionary card.
- Press Ctrl+Alt+T to tune helper sizes, colours, and positions while
  watching. Drag the tuning window by its title bar.
- Press Ctrl+Alt+S to save the watched area with its helpers for debugging.
  Dictionary lookup is now Ctrl+Alt+D.
- Watching uses less CPU between text readings. Choosing an application
  update now downloads and installs it in one operation.

## 0.80.11 - Faster word searches and clearer vertical captures

- Searching by part of a reading, Japanese spelling, or English meaning
  is quicker.
- Vertical captures read sideways Latin words and nearby punctuation
  more accurately.
- More compound verbs and expressions with several auxiliaries lead
  to the right dictionary entry.
- Dictionary imports prepare the search indexes automatically, and
  searches are safer during startup.

## 0.80.9 — Quicker examples and better vertical reading

- Searching example sentences is quicker, including searches for part of
  a Japanese sentence or its English translation.
- Vertical Japanese captures read more accurately, including small kana
  and characters at the ends of columns.
- More polite and humble expressions, and words with several auxiliaries,
  lead to the right dictionary entry.
- The first start after this update takes longer once, while KaiwaLens
  prepares the dictionaries for quicker sentence searches.

## 0.80.8 — A plainer examples page

- The examples page shows the sentences and nothing else: the switch
  and the note about underlines are gone. Words you know are still
  underlined solid, new words dotted.
- A word's reading and meaning are no longer repeated above its
  sentences. They still head each group when the sentences belong to
  different words.
- The tray icon's tooltip shows the version only.

## 0.80.7 — In the tray, and a speaker on the card

- KaiwaLens lives in the tray alone: it no longer adds a button to the
  taskbar.
- Settings, the Anki deck list and the welcome screens are no longer
  see-through.
- The word card opens larger, and its buttons move to a second line
  instead of running off the edge.
- Hear it is a speaker button. Point at it to see what it does.
- Words you save to Anki get KaiwaLens's own card: the word large, its
  reading over it on the back, every meaning, an example sentence with
  the word marked, and its level. Anki makes it on your first save.
- The level and word-class tags you turn on in Settings now reach Anki.
- KaiwaLens takes less space on disk.

## 0.80.6 — Cards that open at once

- The first word you point at after a capture opens its card at once.
  Before, it could take a second, and the screen stood still while it did.
- KaiwaLens keeps answering while it works: looking words up, searching
  the dictionary, talking to Anki and saving your settings no longer
  freeze its windows. Where an answer takes a moment, it says what it is
  doing until the answer is in.
- The first start after this update takes a few seconds longer, once,
  while KaiwaLens prepares the dictionaries for quicker lookups.

## 0.80.5 — New dictionaries, offered where you see them

- When newer dictionaries are out, or yours are too old for this
  version, KaiwaLens says so in a window when it starts, with a button
  that downloads them. Before, only Settings said so.
- Downloaded dictionaries install at once: KaiwaLens restarts by itself
  to put them in, and says when they are in.

## 0.80.4 — A quicker start, and KaiwaLens for other programs

- This version needs the current dictionaries. KaiwaLens says so when it
  starts; download them in Settings, under “Dictionaries”.
- KaiwaLens is ready to read sooner after it starts, and the reading
  strip reads a line in two thirds of the time it took.
- The command line that comes with KaiwaLens on Windows, kaiwa_cli, now
  gives what KaiwaLens makes of Japanese text to scripts and other
  programs: the words of a line, a word's dictionary form, its grammar,
  its conjugation and its dictionary entry, as text or JSON.

## 0.80.3 — A fix for lines that start with a small kana

- KaiwaLens no longer closes when a line it reads starts with a small
  kana, such as ゃ or っ, as text cut from the screen sometimes does.

## 0.80.2 — The right verb on more cards

- A word's card leads with the verb it belongs to more often: なって is
  なる's, いました is いる's, された is する's. Before, a rarer verb could
  win.
- A verb made of two verbs, like 闘い抜いた or 訴え続けて, has a dictionary
  form on its card even when the dictionary has no entry for the pair.
- An abbreviation in Latin letters, like SMBC, reads as one word, not a
  letter at a time.

## 0.80.1 — KaiwaLens reads Japanese its own way

- KaiwaLens now splits and reads Japanese with its own engine, built
  over the releases since 0.70.50, and it splits more of a sentence
  the way a reader does than the splitter it replaced.
- A new install offers the dictionaries on its first start again. Some
  new installs of 0.70.52 skipped the offer; if yours did, choose
  Install the dictionaries in the menu.
- Look up 来たり, したり or 見られ on its own and its card leads with the
  verb: 来る, する, 見る.

## 0.70.52 — Numbers whole, and the verb the book names

- A number reads as one word: 2010年 is 2010 and 年, no longer four
  separate digits.
- Look up せん, せず, せずに or 来させる on its own and its card leads with
  the verb the textbooks teach: する, or 来る.

## 0.70.51 — The reading strip at the size of what it reads

- In Watch, the reading strip shows its words as big as the subtitles it
  reads: large subtitles, a large strip; small ones, a smaller one, never
  too small to read.

## 0.70.50 — One way of reading, on every install

- New names and loanwords the dictionary does not know stay whole in the
  reading strip, and their card says so, instead of showing a word hidden
  inside them.
- A compound's card offers its parts on every install: 自動販売機, then
  販売. Take the newer dictionaries when KaiwaLens offers them.
- The 1 GB word-splitting download is no longer needed and no longer
  offered: KaiwaLens now splits as well without it. If you downloaded it,
  its folder of about 724 MB beside your dictionaries can be deleted
  (Settings, Help, Where your files are).

## 0.70.49 — Words read as the book reads them

- Verbs such as 来た, 飛んだ and される are read as verbs on every install,
  without the larger word-splitting download. Take the newer dictionaries
  when KaiwaLens offers them.
- Many more forms find their word: honorific and humble verbs
  (いらっしゃいます, お願いいたします), giving and receiving (買ってあげる,
  教えてもらう), older spellings (思ふ, 行かう), Kansai and rough speech
  (やめてまう, すげえ), and katakana endings (走りマス).
- Settings are in tabs: General, Word card, Reading strip, Text
  recognition, Dictionaries and Help.

## 0.70.48 — Settings, in order

- When newer dictionaries are published, KaiwaLens says so once from the
  notification area, and Settings offers the download.
- Settings is in sections, in the order you meet them. What only an
  expert would change is under Advanced in each section.
- Text recognition is one choice, from fastest to most accurate.
- The word card can show the reading in letters, Hepburn (taberu) or
  Polivanov (табэру): choose it in Settings, under Word card.

## 0.70.47 — A tour, and a fuller word card

- A new tour shows KaiwaLens on a pretend screen, from the first start,
  before the dictionaries arrive: each step is shown, then you do it.
- Four chapters: reading something on screen, the word card, following a
  video, and where everything else is. Show me around opens them, in the
  notification-area menu and in Settings, which lists where you are.
- The word card shows the pitch of 日本 read にほん, and of other words
  whose reading the accent dictionary files under another name.
- A captured line, the reading strip and the card's example sentences
  show a sentence in the same words, and pointing at one looks up that
  word: なる in になることがある, not 鳴子.
- Conjugation tables are right for ある (ない), くださる (くださいます),
  出て行く (出て行って), 分かる and かっこいい (かっこよかった).
- 食べません is named as negative, not past; 高そう and 行かへんかった
  are read as one word.
- Grammar notes no longer appear on すばらしいです, そうなんだ,
  どうでもいい or かわいそうだ, and ～かねません means "might well".
- Half-width katakana and stretched words such as すご～い can be looked
  up.
- The Kanji page draws a kanji as it is written: play, pause, and step
  stroke by stroke.
- Under each kanji, the kanji that look like it, with the part that
  differs (彳 → 扌). Press one to open it.
- The Word page has the word's conjugation table, with the form you
  looked up marked.
- When the dictionary and the word-splitting data class a word
  differently, the card shows both.
- A compound's card offers its parts after it: 自動販売機, then 自動,
  販売 and 機.
- Example sentences underline the words you know with a solid line and
  new words with a dotted one. Known words are your Anki cards and
  My words.
- Add to my words, on the Word page, keeps a word on your list.
- One new word first: a switch on the Examples page puts sentences with
  a single new word at the top.
- On Linux, Hear it speaks words aloud through speech-dispatcher. Without
  a Japanese voice, the card names the packages to install.
- On Linux, KaiwaLens notices when you copy Japanese text, as on Windows.
- Watch pauses while your screen is locked and looks again when you
  unlock it, on every system.
- When the desktop refuses something KaiwaLens needs, such as sharing the
  screen, a shortcut or a tray, it says so once, in your language, with
  what to do. After you refuse to share the screen it does not ask again
  until you capture or start Watch yourself.
- Ubuntu's older GNOME, which cannot give KaiwaLens a shortcut, is now
  named, with the command to bind instead.
- What each Linux desktop allows, and what to send with a bug report:
  docs/LINUX.md.

## 0.70.46 — More forms recognised

- More forms are recognised: 静かだったら, 大丈夫だろう, 高くありません,
  食べれる, 来まい, くれ, 見んな, 行かなくちゃ, 食べたっていい and more.
- Conjugation tables follow the word's dictionary class: 分かる, する and
  静かに come out right.
- Counters read correctly in captures: 3～4個食べたら is 個 and 食べたら.

## 0.70.45 — Plainer words, steadier start

- The interface speaks more plainly: shorter labels and messages
  throughout.
- KaiwaLens no longer closes at start when no monitor is found or the
  display is asleep.
- Less processor time while it waits, on screens where the display does
  not set the pace.
- The kanji page shows the readings without hover explanations.

## 0.70.44 — Wayland works, and big kanji diagrams

- Linux: on Ubuntu's GNOME the screen is read, hovering a word opens its
  card, a click pins it and Escape closes the popups. The package also
  loads its grammar rules now; 0.70.43's could not.
- Hover a kanji's stroke diagram to see it large.
- More verb forms are recognised: 来る written in kanji, ないで, ても,
  だろう and でしょう, てほしい, つつ, てみせる, たがる and more.

## 0.70.43 — Reads Wayland desktops, and looks words up whole

- Linux: on a Wayland desktop (Ubuntu's GNOME, Kubuntu's Plasma) KaiwaLens
  reads the screen through the desktop's own sharing dialog and asks it for
  the keyboard shortcuts. The dialog appears once; the desktop remembers
  your answer.
- Furigana printed on the page is no longer offered as words of its own.
  Settings > Recognition has the switch if you want it back.
- Words are looked up whole: 手 no longer appears under ておいて, する verbs
  keep their own entry, and ～てからでないと is recognized as one phrase.
- The update window says "Downloading…" while it downloads. A dropped
  download resumes where it stopped, and a failed install says so and
  names the folder.
- Kotoba Battle is no longer part of KaiwaLens: the installer brings
  KaiwaLens alone. The game continues as a program of its own.
- Vertical text keeps its shape after a message or a tour window opens.

## 0.70.42 — Words need a dictionary, and now it says so

- Reading text before the dictionary is installed now says so, instead of
  showing the kanji one by one. The tray menu offers the download until
  it is done.

## 0.70 — Your files where Windows keeps them

- The installer asks whether to install KaiwaLens for you only, which
  needs no administrator, or for everyone on the computer.
- Your dictionaries, words and settings now live where Windows keeps each
  program's own files, no longer beside the program. Settings > Where
  your files are shows them, and opens the logs folder.
- Updating from an earlier version moves your files on the first start
  and says so once; nothing is downloaded again. Removing the previous
  version asks an administrator's approval once.
- If KaiwaLens crashes, it saves a crash report you can attach when you
  tell us about it. Settings shows where.
- Installed for everyone on a shared computer, each account keeps its own
  dictionary and words. An update there needs an administrator, and
  KaiwaLens says so instead of downloading what it cannot install.
- Uninstalling asks whether to delete your files too, and how much space
  they take. They are kept unless you say yes.

## 0.60.40 — Vertical text reads as columns

- Text written top to bottom now shows as columns, as a Japanese page
  prints it: the long vowel mark ー runs down the column, brackets and
  dashes turn with it, and small kana sit where they belong.
- A word in a column is one word: point at any character of it and the
  whole word lights up and opens its card.
- Vertical text is read more accurately, so long vowel marks and small
  kana are no longer dropped from it.
- Japanese and all other text is sharper, and rare kanji and symbols
  that used to show as empty boxes now draw.
- Example sentences on the word card are made of words: point at one for
  its reading and meaning, click it to open its card. The examples are
  headed by the word they belong to.
- A reading that is written the same way twice is shown once on the card.
- The card opens faster when you point at a word right after a capture.
- Stroke-order numbers sit beside their strokes instead of on them.
- Starting KaiwaLens while it is already running no longer opens a second
  copy.
- No white window flashes when KaiwaLens starts.

## 0.40.39 — The reading strip has its switch

- Settings > Reading strip now has the switch the 0.40.32 notes promised:
  show one line under the video, or the boxes over it.
- Vertical text is read in the right order: a subtitle written in two
  columns is read right column first, on the strip and when you press
  Space through the words.
- One Anki setting for everything: the deck and note type in Settings >
  Flashcards are used by the word card, the game and the command line.
  If you had set a deck for the game before, set it again there.
- The Anki deck browser no longer freezes while it fetches a preview
  card, and the game says how old its Anki cards are when it starts
  without a fresh sync.
- In the game, a word you get wrong is asked at an easier level next
  time, not the same one.

## 0.40.38 — Only Japanese is looked up

- Text that is not Japanese - a name in Latin letters, a bracketed
  abbreviation, a score - is no longer looked up, so the card stays on
  the word you were reading.
- On the card, point at a related word to see its reading, and click it
  to open its own card. Related words now show their meanings.
- The log file is complete again. Some lines used to be cut short when
  two parts of the application wrote at once, which made bug reports
  harder to read.

## 0.40.37 — Save a word to Anki from its card

- The word card has a row of buttons: Save to Anki, Grammar, and Related
  words - words that sound the same, the opposite, and words of the same
  family. Choose the Anki deck and note type in Settings > Flashcards.
- A word you saved to Anki is shown as one you are learning on the
  reading strip.
- On the reading strip, rest the pointer on a word to open its card, or
  on the coloured squares to see what the colours mean. Settings >
  Reading strip sets how many days make a word learning or known.
- The reading strip shows a line's translation when the line is one of
  the example sentences, says so when there is none, and can use a
  translator you set in Settings > Reading strip.
- Kanji that showed no stroke order now show it.

## 0.40.36 — Space goes to the word it marks

- Space and Shift+Space open the card for the word they mark, one word
  per press, and step over punctuation instead of stopping at it.
- Pointing at the end of a word opens that word, not the next one.
- The update window keeps one width while it downloads, with its message
  under the version numbers, and has no second title bar.
- The practice page shows the KaiwaLens icon.

## 0.40.35 — Only Japanese, and an update window of its own size

- When an update is available, its window opens at its own size in the
  middle of the screen, instead of covering the whole screen.
- Text that is not Japanese is left alone when you capture or watch:
  English menus, scores and the like get no word boxes. A capture that
  found only such text says so.
- For a word written in kana, the Kanji tab shows the kanji of the
  spelling on the card and no others. A kanji without stroke order is
  shown as the character itself.

## 0.40.34 — A card that stays on its word, and ready for other languages

- Click a word and its card stays on it: pointing at other words no longer
  replaces the card until you close it. The word is marked in the text.
- Press Space to go to the next word and Shift+Space to go back, with the
  card open. Each one opens its card as a click does.
- Punctuation between the words is no longer looked up when you point at
  it, and Space steps over it.
- Settings has a Language list. For now it holds English and Automatic, which
  follows Windows. A Russian translation is written and waits for a fluent
  speaker to read it: a language appears in the list only once someone has.
- Words fit their windows. The update window, its buttons and status messages
  grow to their text instead of cutting it off, which some did in English
  too.
- What's New shows every change in full. Longer ones used to stop after their
  first line.
- Some messages say things more plainly. The word card says "Looked up 5
  times" where it said "5th lookup", and the counts in the dictionary and
  Anki windows read naturally for any number.
- The setup, grammar, card preview and update windows open in their usual
  place once, forgetting where you last moved them.

## 0.40.33 — Setting up takes minutes, not an evening

- The first launch now downloads the dictionaries already built: about 280 MB
  instead of roughly 800 MB, and minutes instead of tens of minutes. You end
  up with exactly the same dictionaries.
- When the download finishes, KaiwaLens restarts once to put them in place.
  It takes a few seconds and the window comes back by itself.
- You still see the licences and still accept them before anything downloads.
  The data is contributed by volunteers on their terms, and that is true
  however it reaches you.
- Building the dictionaries from their original sources is still there, in
  Settings. Turn it on when you want data newer than the last published
  dictionaries, or when the download cannot reach us.

## 0.40.32 — Follow along with video

- The word card now opens in its own window. You can move it, resize it, and
  it remembers the size you chose.
- Installing now asks for administrator. That is new: it lets KaiwaLens
  save a crash report if it ever stops working, which it could not do before.
  The application itself still installs into your own user folder.
- Watch mode can show one line under the video instead of boxes over it: the
  sentence word by word, with the reading above each word.
- Words on that line are coloured by how often you have looked them up, so
  the ones you keep forgetting stand out.
- The old boxes are still there. Turn the line off in settings to get them
  back, and you can switch while you are watching.

## 0.40.31 — Learn new words, and fewer games that were not working

- "Learn New Words" on the games menu. It deals you a day's words you have
  not met, a few at a time around one kanji, inside a real sentence. You
  guess the meaning before it is shown.
- Words you miss come back once, later the same day, in a different sentence.
- Text size on that screen is yours to set, and it is remembered.
- Jukugo Dominoes and Kanji Solitaire are gone from the menu. Both were
  experiments and the Chain Puzzle is what they were experiments towards.

## 0.40.29 — The word game prototypes, and a card game lab

- Five card-game prototypes you can play from the command line, to try
  designs before they cost a screen.
- A word you name in Jukugo Dominoes is now accepted in the order you wrote
  it, and capturing no longer costs you your next draw.

## 0.40.28 — The word card lands where you are looking

- The word card opens beside the text you captured instead of at the bottom
  of the screen, and it can be moved and resized.
- Very large text is read correctly. Headlines and flash cards used to come
  back as nothing at all.
- Looking up a word written in kana answers with the words actually written
  that way, rather than burying them.
- The keyboard reaches every window.
