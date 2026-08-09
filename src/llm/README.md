# src/llm — parked

`llm.cc` is a thin llama.cpp wrapper: load a GGUF model, run a prompt, return
the completion. It was written for the Telegram bot's `/explain` command and
moved here when the bot was removed (#293), because it never depended on the
bot — only on `llama.h` and the logger.

## Status: not built

There is **no CMake target for this directory.** Nothing compiles it, nothing
tests it, and CI does not check it. It is kept because the decision on whether
KaiwaLens should embed a local LLM at all is still open, and deleting the code
would make revisiting that decision more expensive than it needs to be.

Being honest about the consequence: **unbuilt code rots.** The llama.cpp API
moves quickly, and this file will drift out of compatibility with the pinned
submodule without anyone noticing, because no build will ever tell us. Treat it
as a starting point to be re-verified, not as working code.

## What it would cost to keep

The `externals/llama.cpp` submodule is roughly **248 MB** (94 MB checkout,
154 MB of history) — the single largest thing in a full clone.

## If the answer turns out to be "no"

Remove both in one go:

```sh
git submodule deinit -f externals/llama.cpp
git rm -f externals/llama.cpp
rm -rf .git/modules/externals/llama.cpp
git rm -r src/llm
```

Nothing is lost permanently — both are recoverable from history.

## If the answer turns out to be "yes"

Note that the OCR path already talks to an external llama.cpp **server** over
HTTP (see the base64 comment in `src/kaiwa_app/ocr_processor.cc`). Running the
model out-of-process is worth weighing against linking it in: it keeps a large,
fast-moving dependency out of the build, and out of the desktop app's memory.
