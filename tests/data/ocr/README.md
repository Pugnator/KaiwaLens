# OCR benchmark corpus

Real screenshots with the text they contain, for `kaiwa_bench` (#380).

Speed alone is not an improvement: an engine that recognises less is faster
and worse. Every case here carries its expected text so the benchmark reports
accuracy beside timing, and a change that trades one for the other is visible
rather than silent.

## Layout

One directory per case:

```
tests/data/ocr/<case>/
├── image.png      the capture, exactly as it came off a screen
└── expected.txt   the text in it, in reading order
```

The case name is what the report calls it, so it should say what the case
tests rather than count.

## The expected text

Written the way a reader reads it: top to bottom, left to right, one source
line per line. It is compared after collapsing whitespace and line breaks,
because where the engine chooses to break a line is a layout decision, not a
recognition error — what is scored is which characters it read.

Punctuation counts. `「` and `」` are as much part of the text as any kanji,
and an engine that drops them is worse at Japanese, not tidier.

## Cases

| case | what it is | why it is here |
|---|---|---|
| `subtitle_line` | one headline-sized line, 20 characters | the shape Watch mode reads all day: short, large, one line |
| `article_dense` | six wrapped lines of body text, 915 characters | the opposite end — small glyphs, many lines, and the case where per-line costs multiply |
| `large_text` | a four-line logo lockup, the largest glyphs in the corpus | where the overlay is drawn ON the source, so misalignment is visible to the pixel; also mixed Latin and kana at the same size |
| `large_text2` | one word at flash-card size, 250px tall, over a small `N5` badge | past the size DB was trained on: the probability map goes hollow and the headline shatters into stroke specks unless detection re-runs at a coarser scale (#386). The badge is in the expected text because it is on the screen — it is also what proves the rescue did not cost the small print |
| `tategaki` | four columns of vertical text, 34 characters, off a page about writing modes | the writing direction the popups lay out one glyph per line. Reading order runs right to left, column by column, which is what `PopupText::readingOrder` (and this bench's join) must get right; and the engine reads columns far worse than rows — CER 94% when the case was added on 2026-09-25, 35.3% on 2026-09-26 before the column was turned instead of cut into squares, 20.6% after (#399; what remains: ー dropped in ワールド, small ェ read full-size, the sideways W3C。) |

## Adding a case

Capture it rather than rendering it. The point of this corpus is the mess a
real screen produces — subpixel antialiasing, JPEG-ish artefacts, the site's
own font — and a synthetically rendered image quietly removes exactly the
difficulty the benchmark exists to measure.

Worth having and still missing: a dense UI with mixed Latin and Japanese,
and something genuinely small.

A case whose expected text leaves out something the screen plainly shows
scores a correct read as an error, so every legible character goes in —
including the badges and furniture around the text the case is named for.
