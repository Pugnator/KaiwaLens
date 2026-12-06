## What changes, and why

<!-- One change per pull request. Say what a user or a developer will see differently, and the reason. -->

## How it was checked

<!-- The test you added or ran, by name; what you tried by hand and on which system. -->

## Before merging

- [ ] The checks in `CONTRIBUTING.md` pass: clang-format, `record_call.py --check`, `check_lang.py`, `check_platform_boundary.py`, `check_contrast.py`.
- [ ] A bug fix comes with the case that failed; a new rule about Japanese is a Lua entry with a test, not a C++ branch.
- [ ] New interface text is in the language files and says the bare fact, with no filler.
- [ ] A change a user can see has a line in `RELEASE-NOTES.md`, in plain language.
- [ ] Nothing from a book is copied in; sources are cited, not quoted.
- [ ] Commit subjects are 71 characters or fewer and say what the commit does.
