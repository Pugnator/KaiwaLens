#!/usr/bin/env python3
"""Keep docs/ENGINE-CLI.md and kaiwa_cli's answers in step (spec 038,
contracts/answers.md).

kaiwa_cli --json writes the answers docs/ENGINE-CLI.md describes, and other
programs read them: a field the page does not name is one a reader cannot know
about. tests/lua/test_cli_verbs.lua runs every verb through the built program
and records its answers in tests/data/cli/<verb>.json, the error answers in
errors.json; this tool holds them to the page.

  --schema     every recorded answer has v 1; its envelope's fields, and the
               fields of its result at any depth, are named on the page (the
               envelope's under "### The envelope", a verb's under its own
               "### <verb>"); its error code is one under "### Errors"; every
               verb the page has has a recording, and every recording a verb.
               On the committed recordings every push; after the suite at a
               release.
  --self-test  the tool's own cases, on tests/data/cli/fixtures/.

The page's answers are its "## The answers" section. A field is a name in
backticks in the first cell of a table row there; a cell may name several
(`start`, `end`).

Exit: 0 clean, 1 something is wrong, 2 the page or the recordings are missing.
"""
import argparse
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(ROOT, "docs", "ENGINE-CLI.md")
RECORDINGS = os.path.join(ROOT, "tests", "data", "cli")
FIXTURES = os.path.join(RECORDINGS, "fixtures")
ANSWERS = "The answers"
ENVELOPE = "The envelope"
ERRORS = "Errors"
INLINE = re.compile(r"`([^`\n]+)`")


def rel(path):
    """@p path relative to the repository, or as given when it is elsewhere."""
    try:
        return os.path.relpath(path, ROOT).replace("\\", "/")
    except ValueError:  # another drive
        return path


def read_page(path):
    """{### heading: the names in its tables' first cells} of ## The answers."""
    sections, current, inside = {}, None, False
    for line in open(path, encoding="utf-8").read().splitlines():
        if line.startswith("## "):
            inside = line[3:].strip() == ANSWERS
            current = None
        elif inside and line.startswith("### "):
            current = line[4:].strip()
            sections[current] = set()
        elif inside and current is not None and line.startswith("|"):
            first = line.split("|")[1]
            if first.strip() and not set(first.strip()) <= set("-: "):
                sections[current].update(name.strip() for name in INLINE.findall(first))
    return sections


def walk(value, path):
    """(where, key) of every object key in @p value, at any depth."""
    if isinstance(value, dict):
        for key, inner in value.items():
            yield f"{path}.{key}", key
            yield from walk(inner, f"{path}.{key}")
    elif isinstance(value, list):
        for item in value:
            yield from walk(item, f"{path}[]")


def check(doc, recordings, out=print):
    """Hold the answers recorded in @p recordings to the page @p doc."""
    if not os.path.exists(doc):
        out(f"{rel(doc)}: missing")
        return 2
    if not os.path.isdir(recordings):
        out(f"{rel(recordings)}: missing; tests/lua/test_cli_verbs.lua writes the recordings")
        return 2
    sections = read_page(doc)
    envelope, errors = sections.get(ENVELOPE), sections.get(ERRORS)
    if not envelope or not errors:
        out(f"{rel(doc)}: no '### {ENVELOPE}' or '### {ERRORS}' under '## {ANSWERS}'")
        return 1
    verbs = {heading: names for heading, names in sections.items() if heading not in (ENVELOPE, ERRORS)}
    recorded = {name[:-5] for name in os.listdir(recordings) if name.endswith(".json")}

    problems = []  # in order, each once: a field missing from the page fails in every answer that has it

    def say(message):
        if message not in problems:
            problems.append(message)

    for verb in sorted(set(verbs) - recorded):
        say(f"{verb}: no recording in {rel(recordings)}; tests/lua/test_cli_verbs.lua writes it")
    for name in sorted(recorded - set(verbs) - {"errors"}):
        say(f"{name}.json: a verb the page does not have")
    answers_checked = 0
    for name in sorted(recorded):
        path = os.path.join(recordings, name + ".json")
        try:
            with open(path, encoding="utf-8") as file:
                answers = json.load(file)
        except ValueError as e:
            say(f"{name}.json: not JSON: {e}")
            continue
        if not isinstance(answers, list) or not answers:
            say(f"{name}.json: not a list of answers")
            continue
        for number, answer in enumerate(answers, 1):
            answers_checked += 1
            where = f"{name}.json, answer {number}"
            if not isinstance(answer, dict):
                say(f"{where}: not an object")
                continue
            if answer.get("v") != 1:
                say(f"{where}: v is {answer.get('v')!r}, not 1")
            for key in answer:
                if key not in envelope:
                    say(f"{name}.json: the envelope's {key} is not on the page")
            for part in ("error", "licence"):
                if isinstance(answer.get(part), dict):
                    for key in answer[part]:
                        if key not in envelope:
                            say(f"{name}.json: {part}.{key} is not on the page")
            if isinstance(answer.get("error"), dict) and answer["error"].get("code") not in errors:
                say(f"{where}: the error code {answer['error'].get('code')!r} is not on the page")
            if "result" in answer:
                fields = verbs.get(name)
                if fields is None:
                    say(f"{where}: a result, in the recording of no verb")
                    continue
                for field, key in walk(answer["result"], "result"):
                    if key not in fields:
                        say(f"{name}.json: {field} is not on the page under '### {name}'")
    for problem in problems:
        out(problem)
    out(f"answers: {answers_checked} checked against {rel(doc)}, {len(problems)} wrong")
    return 1 if problems else 0


def self_test():
    """The fixture cases: each folder of tests/data/cli/fixtures/ against
    fixtures/page.md, with the verdict it must get."""
    doc = os.path.join(FIXTURES, "page.md")
    cases = [
        ("good", 0, None),
        ("extra_field", 1, "result.words[].colour is not on the page"),
        ("unknown_verb", 1, "frob.json: a verb the page does not have"),
        ("missing", 1, "split: no recording"),
        ("old_version", 1, "v is 2, not 1"),
        ("bad_code", 1, "the error code 'oops' is not on the page"),
    ]
    failed = 0
    for folder, want_code, want_said in cases:
        said = []
        code = check(doc, os.path.join(FIXTURES, folder), out=said.append)
        text = "\n".join(said)
        if code != want_code or (want_said and want_said not in text):
            failed += 1
            print(f"self-test {folder}: exit {code} (wanted {want_code})" +
                  (f", without '{want_said}'" if want_said and want_said not in text else "") + "\n  " +
                  text.replace("\n", "\n  "))
    print("self-test: all cases as expected" if not failed else f"self-test: {failed} case(s) wrong")
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--schema", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--doc", default=DOC)
    parser.add_argument("--recordings", default=RECORDINGS)
    args = parser.parse_args()
    if not (args.schema or args.self_test):
        parser.error("say --schema, --self-test or both")
    code = 0
    if args.self_test:
        code = max(code, self_test())
    if args.schema:
        code = max(code, check(args.doc, args.recordings))
    return code


if __name__ == "__main__":
    sys.exit(main())
