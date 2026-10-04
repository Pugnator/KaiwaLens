# Recorded answers of kaiwa_cli

Each `<verb>.json` here is the answers of `kaiwa_cli <verb> --json` to the
known words `tests/lua/test_cli_verbs.lua` asks it, a JSON array with an
answer a line; `errors.json` is the error answers it provoked. They are read
by `tools/check_engine_cli.py --schema`, which holds every field to
`docs/ENGINE-CLI.md` (spec 038). They are committed so the gate runs on every
push without a corpus; the suite rewrites them, and a change to an answer
shows in the diff.

`fixtures/` holds the check's own self-test cases: `page.md`, and a folder of
recordings a case, each with the verdict the check must give it.
