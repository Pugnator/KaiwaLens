# Recorded answers of kaiwa_cli

Each `<verb>.json` here is one answer of `kaiwa_cli <verb> --json`, written by
`tests/lua/test_cli_verbs.lua` when it runs the verb on its known word, and
read by `tools/check_engine_cli.py --schema`, which holds every field to
`docs/ENGINE-CLI.md` (spec 038). They are committed so the static gate can
run without a corpus; the suite rewrites them, and a change to a verb's
answer shows in the diff.

`fixtures/` holds the check's own self-test cases.
