# OCR benchmark corpus

Real screenshots with the text they contain, for `kaiwa_bench` (#380).

The `video/` directory is the long-running Watch corpus. Each `.webm` is a
real source recording; a matching `.ja-orig.srt` supplies reference subtitle
text when one is available, and a matching `.opus` keeps the extracted sound
for future Hear/ASR measurements. The videos are not part of the normal OCR
smoke suite because they are large and the run needs `ffmpeg`.

The filenames keep a readable title slug and the original YouTube ID:

| stem | source |
|---|---|
| `uchi-momo-training-university-student__1wIrrKrXjGY` | [うちももを鍛えたい大学生](https://www.youtube.com/watch?v=1wIrrKrXjGY) |
| `harley-riders-cafe-autumn-touring__2zIpiwSH0_c` | [ハーレー乗りが集まるカフェへ！バイク仲間と走る休日が最高すぎた【秋のツーリング】](https://www.youtube.com/watch?v=2zIpiwSH0_c) |
| `harley-snow-tour-delivery-trouble__EdGDIT2WRm8` | [大雪の中を仲間とハーレーで走ります](https://www.youtube.com/watch?v=EdGDIT2WRm8) |
| `okayu-racing-master-gameplay__IixrJzaYlLc` | [【奮闘】レースゲームでも一生懸命！](https://www.youtube.com/watch?v=IixrJzaYlLc) |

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
| `article_dense` | six wrapped lines of body text, 305 characters | the opposite end — small glyphs, many lines, and the case where per-line costs multiply |
| `large_text` | a four-line logo lockup, the largest glyphs in the corpus | where the overlay is drawn ON the source, so misalignment is visible to the pixel; also mixed Latin and kana at the same size |
| `large_text2` | one word at flash-card size, 250px tall, over a small `N5` badge | past the size DB was trained on: the probability map goes hollow and the headline shatters into stroke specks unless detection re-runs at a coarser scale (#386). The badge is in the expected text because it is on the screen — it is also what proves the rescue did not cost the small print |
| `tategaki` | four columns of vertical text, 34 characters, off a page about writing modes | the writing direction the popups lay out one glyph per line. Reading order runs right to left, column by column, which is what `PopupText::readingOrder` (and this bench's join) must get right; and the engine reads columns far worse than rows — CER 94% when the case was added on 2026-09-25, 35.3% on 2026-09-26 before the column was turned instead of cut into squares, 20.6% after (#399; what remains: ー dropped in ワールド, small ェ read full-size, the sideways W3C。); 8.8% on 2026-10-11 after adaptive glyph reflow and recovering clipped column-end punctuation (spec 040). The long mark, small ェ and terminal punctuation now read correctly; the mixed sideways W3C still contributes three errors |

## Linux and Windows

The same engine, models and pre-processing on both, so the same screenshot
should read the same (spec 026, SC-003: every case within half a point of
CER). The Linux model check compares it against `windows_bench.json` -
`kaiwa_bench`'s own output on Windows - and keeps its run as an artifact.
After a change that moves Windows' numbers, refresh the reference from a
Windows build:

```
kaiwa_bench --iterations 3 --json tests/data/ocr/windows_bench.json
```

Measured 2026-09-27, one machine (i7-7700, 4 OCR threads), Windows natively
and Linux in the Ubuntu 22.04 CI container. The CER is identical in every
case; the timings are the same machine's, and are not what SC-003 compares.

| case | chars | CER Windows | CER Linux | OCR p50 Windows | OCR p50 Linux |
|---|---:|---:|---:|---:|---:|
| `article_dense` | 305 | 0.0% | 0.0% | 1692 ms | 1054 ms |
| `large_text` | 25 | 4.0% | 4.0% | 1025 ms | 936 ms |
| `large_text2` | 9 | 0.0% | 0.0% | 571 ms | 476 ms |
| `subtitle_line` | 20 | 0.0% | 0.0% | 308 ms | 151 ms |
| `tategaki` | 34 | 20.6% | 20.6% | 326 ms | 231 ms |

Still to add: the owner's Linux laptop (Ubuntu 26.04), the machine a learner
would have.

## Adding a case

Capture it rather than rendering it. The point of this corpus is the mess a
real screen produces — subpixel antialiasing, JPEG-ish artefacts, the site's
own font — and a synthetically rendered image quietly removes exactly the
difficulty the benchmark exists to measure.

Worth having and still missing: a dense UI with mixed Latin and Japanese,
and something genuinely small.

## Running the video corpus

Build `kaiwa_bench` with the OCR models, then run from the repository root:

```
python tools/video_ocr_bench.py \
  --bench build/bin/kaiwa_bench \
  --output build/video-ocr.json
```

On Windows, use `build\\bin\\kaiwa_bench.exe` for `--bench`. The tool samples
the midpoint of each subtitle cue, crops the bottom 35% of the frame (the
corpus videos place subtitles there), and asks `kaiwa_bench` to report
character error rate, OCR p50/p95, tokenization, and card timing. It samples
the first 100 cues from each video by default; use `--limit`, `--stride`, or
`--video <stem>` to control the run. `--keep build/video-ocr-frames` retains
the generated cases so a bad cue can be inspected. A video without a matching
`.ja-orig.srt` is listed as performance-only instead of being scored as a
failed OCR case. These subtitle exports use overlapping cues as rolling
replacements: the expected text is the active cue with the latest start time
at the sampled midpoint. A single cue can still contain multiple visual lines;
concatenating every active cue would score text that is not present in the
frame as insertions.

The same run can score the extracted audio with a downloaded ASR model:

```
python tools/video_ocr_bench.py \
  --bench build/bin/kaiwa_bench \
  --asr build-asr/bin/kaiwa_asr \
  --asr-model build-asr/models/sensevoice-small \
  --output build/video-ocr-asr.json
```

For each selected cue it extracts a short, padded 16 kHz mono WAV, sends all
segments through one `kaiwa_asr file` process, and reports per-cue and corpus
character error rate, recognition latency, wall time, and real-time factor.
This is a subtitle-aligned utterance test; padding, music, and subtitle timing
can still make its CER differ from live Hear.

This is an evaluation harness, not a release gate yet. Compare its JSON on the
same machine and model configuration; OCR timing depends strongly on hardware.

A case whose expected text leaves out something the screen plainly shows
scores a correct read as an error, so every legible character goes in —
including the badges and furniture around the text the case is named for.

Measured 2026-10-11 on Windows with PP-OCRv5 mobile, four threads and three
iterations: tategaki CER is 8.8% (3/34), OCR p50 579.8 ms. The four horizontal
CERs remain 0%, 4%, 0%, 0%; `windows_bench.json` is refreshed. The table above
is the historical Windows/Linux pair; a new Linux comparison remains pending.
Timings from differently loaded runs are not a speedup claim. Pixel regression
cases cover light/dark backgrounds, slender strokes and touching-run fallback;
the real model case pins the three corrected Japanese columns.

Spec 047 follow-up (2026-10-11): sideways Latin runs turn together and small
punctuation stays separate at larger scales. Windows tategaki CER is now 0%
(34/34), with the four horizontal CERs unchanged. Five focused pixel/model
cases pass, including real-source pixels at 1x/1.5x/2x and light/dark pixel
geometry. Latest three-repeat evidence: `specs/047-search-ocr-lemma-followups/ocr-after.json`
from the repository root (tategaki OCR p50 211 ms). These scaled variants use
one captured font; broader mixed-orientation captures and Linux parity remain
pending. Earlier figures above are historical, not current-platform parity.
