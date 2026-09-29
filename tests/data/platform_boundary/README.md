Fixtures for `tools/check_platform_boundary.py --self-test` (spec 026, R17).

Each file under `src/app/` plants one kind of finding the guard must report; `clean.cc`, `comments_only.cc` and `src/kaiwa_platform/win32/allowed.cc` and `src/kaiwa_platform/macos/allowed.mm` must stay clean. Nothing here is compiled. The real scan skips this folder.
