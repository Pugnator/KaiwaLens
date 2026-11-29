# Helper scripts

Everything that builds, checks, measures or publishes KaiwaLens and is not the
program itself lives here. Run them from the repository root; each one finds
the root from its own location. The scripts under *Checks* are the ones CI runs
(`.github/workflows/format_check.yml`).

## Build and package

| Script | What it does |
|---|---|
| `win_build.bat` | The developer build: MSVC, the `msvc-full` preset, into `build-msvc-full`. Passes its arguments to `msvc_build.ps1` (`-Configure` reconfigures first). |
| `msvc_build.ps1` | Enters the Visual Studio x64 environment itself and builds the app and the CLI. |
| `msvc_env.cmd` | Enters that environment in the calling `cmd` session; the other `.cmd` scripts call it. |
| `build_installers.cmd` | Builds the Windows installer and nothing else (no version number is taken, no upload). |
| `build_msix.ps1` | Builds the MSIX package (unsigned: the Store identity is not yet supplied). |
| `linux_build.sh` | Builds on Linux as the Linux CI job does: tests, CLI, application, interface tests, benchmark and OCR suites. |
| `macos_dmg.sh` | Builds the Mac disk image (`.dmg` with the Applications link). |
| `macos_suites.sh` | Runs the macOS developer build's suites on the Mac itself. |
| `msys2_sysroot.py`, `msys2-ucrt64.lock` | Unpack MSYS2's UCRT64 libraries (pinned by SHA-256) for a Windows cross build from macOS or Linux. |
| `convert_ppocrv5_models.sh` | Converts the PP-OCRv5 model files the OCR uses (see `cmake/ppocr_models.cmake`). |
| `gen_embedded.py` | Generates the C definitions of the embedded assets for compilers without inline assembly. |
| `build_fallback_font.py` | Builds `fonts/KaiwaFallback-Regular.ttf`: the glyphs the Japanese font lacks. |
| `gen_vertical_orientation.py` | Generates `vertical_orientation_data.inc` from Unicode's `VerticalOrientation.txt`. |
| `ico_to_png.py` | Splits a Windows `.ico` into the PNGs inside it. |

## Release

| Script | What it does |
|---|---|
| `release_upload.cmd` | Publishes a release to kaiwalens.org: runs the checks, takes the version, tags it, builds the installer (and the Linux package unless told `nodeb`), uploads and verifies. |
| `release_check.py` | Answers "is this tree ready to ship?": the static gates, the suites and the manual checks a person must still do. |
| `release_version.py` | The release's version, VERSION.txt's, checked against the tags (`current`, `latest`, `check`, `tag`). |
| `release_notes_entry.py` | Prints one version's entry from `RELEASE-NOTES.md` as Markdown. |
| `check_shipped_dlls.py` | Verifies every DLL the shipped binaries need is in the build's `bin`. |
| `publish_macos_dmg.sh` | Publishes the Mac disk image beside the Windows installer and the Linux package. |

## Checks (CI runs these)

| Script | What it keeps true |
|---|---|
| `record_call.py` | Every non-trivial function carries `RECORD_CALL()` (`--check` finds the ones that do not; `--write` adds it). |
| `check_lang.py`, `check_lang_allow.txt` | The interface language files: nothing missing, stale or unreviewed in a language that ships. The allow-list gives each deliberate exception a reason. |
| `check_platform_boundary.py` | Nothing specific to one operating system outside the platform layer. |
| `check_contrast.py` | Text contrast in both themes. |
| `check_imgui_frames.py` | The render loop owns the ImGui frame; windows only draw. |
| `check_tour_isolation.py` | The tour uses nothing live. |
| `check_engine_doc.py`, `check_engine_cli.py` | `docs/ENGINE.md` and `docs/ENGINE-CLI.md` match what the code and `kaiwa_cli` do. |
| `check_vertical_forms.py` | Reads the bundled font's vertical tables with fontTools, for the C++ reader to be held against. |
| `run_clang_tidy.py` | clang-tidy over the in-house code, as CI runs it. |

## Tests and measurements

| Script | What it does |
|---|---|
| `run_integration_tests.py` | The unified runner for the Lua and C++ integration suites (`--lua-test`, `--skip-lua`, `--skip-cpp`). |
| `bench_tokenizer_vs_mecab.py`, `mecab_reference.py`, `mecab_reference_strip.lua` | Score the tokenizer against MeCab on the golden corpus, and the reading strip on MeCab's cuts. |
| `bench_corpus_pragmas.py` | Measures whether the corpus database's PRAGMA settings earn what they cost. |
| `audit_sql.py` | Reproduces the SQL audit (`docs/SQL-PERFORMANCE-AUDIT.md`) on disposable copies of the corpus. |
| `profile_engine.lua`, `reading_margin.lua` | Measure the engine's speed, and choose the stemmer's acceptance margin. |
| `profile_watch_runtime.py` | The opt-in real-model Watch experiment: recognition time and processor use (needs `psutil`). |
| `render_jtext_reference.py` | Renders the vertical-text reference page in a headless browser. |
| `hearing_probe.cc` | A console check of the hearing service (permission, which program is under a point, one program's sound). |
| `engine_client.py` | A small client of `kaiwa_cli serve` (`docs/ENGINE-CLI.md`). |

## Data tools

| Script | What it does |
|---|---|
| `decode_char_bin.py` | Turns UniDic's character classes into the Lua table the analyser reads. |
| `fetch_grammar_cases.py`, `fetch_yomitan_cases.py` | Fetch other projects' inflection tests as test sets for the engine (never committed; Yomitan's are GPL-3.0). |
| `grammar_corpus.py`, `grammar_review_import.py`, `grammar_corpus_ocr_night.cmd` | The grammar-corpus tool: from the owner's reference books to confirmed facts with citations. The books and their text never enter the repository. |

## Folders

- `asr_bench/` measures the speech models (its own `README.md`).
- `grammar_corpus/` is the package behind `grammar_corpus.py`.
- `data/` holds `VerticalOrientation.txt`, the Unicode file the generator reads.
