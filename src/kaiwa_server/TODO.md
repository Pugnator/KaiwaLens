# Kaiwa Server REST TODO

This checklist tracks gaps between the public KaiwaLens API declared in `src/kaiwa_core/include/kaiwalens.hpp` and the endpoints currently exposed by the Crow server.

## DictManagement namespace
- [x] Add control endpoints for `DictManagement::cancelUpdate()` and `DictManagement::isUpdateCancelled()` so clients can stop long-running jobs and poll their status. *(Implemented via `/dict/databases/cancel` and `/dict/databases/update/status`.)*
- [x] Surface `DictManagement::updateUniDic()` and `DictManagement::updateOneDictionary(name, force)`; the existing routes only trigger hard-coded update types. *(See `/dict/update/unidic` and `/dict/update/<name>`.)*
- [x] Extend the emptiness checks with routes for `isTatoebaAudioEmpty()`, `isUniDicEmpty()`, and `isWordNetSynonymsEmpty()`. *(Added alongside existing `/dict/empty/*` endpoints.)*
- [x] Consider allowing callers to pass the `force` flag (e.g., via POST body) when triggering update routes. *(All update routes now accept an optional `force` payload flag.)*
- [x] Stream progress from `DictManagement::updateDatabases()` (ties into `ProgressCallback`) instead of returning immediately after a blocking call. *(Background job now publishes progress snapshots consumable through `/dict/databases/update/status`.)*

## Notes namespace
- [x] Complete the Kanji endpoints: add list/export/import/clear handlers and an `is-added` check to match `Notes::notes*Kanji*` helpers.
- [x] Implement the entire sentence notes surface (add/remove/is-added/list/export/import/clear) using `Notes::notes*Sentence*` functions.
- [x] Return structured JSON payloads (success flags, error messages) for parity with dictionary management routes.

## Scripting & utilities
- [x] Expose `runScriptFromTextFile()` so automation scripts can be triggered remotely. *(Available at `/scripts/run`.)*

## Settings namespace
- [ ] Evaluate whether `Settings::getMainDatabasePath()` should be protected or redacted before exposing publicly (currently returned verbatim).

## Unicode utilities
- [x] Provide conversion helpers for `UnicodeConvert::toUTF32()`/`fromUTF32()` to support text tooling over HTTP. *(See `/unicode/to-utf32` and `/unicode/from-utf32`.)*

## Training namespace
- [x] Build REST facades for `Training::JlptTraining` (word selection, examples, number helpers), ideally reusing a shared trainer instance per JLPT level. *(Implemented under `/training/jlpt/{level}` with action dispatch.)*

## Grammar namespace
- [x] Design endpoints that wrap the `Grammar::*Inflector` builders so clients can request conjugation tables from a plain-form input. *(Implemented at `/grammar/inflect`.)*

## Cross-cutting
- [x] Share response/validation helpers (`json_utils.hpp`) so all routes decode Crow payloads consistently and avoid duplicate symbols.
- [ ] Add documentation (OpenAPI/README) describing the REST coverage and linking endpoints back to the underlying KaiwaLens APIs. *(Document should now capture the newly added utility, training, and grammar routes.)*
