#!/usr/bin/env python3
"""Keep docs/ENGINE.md true (spec 035, contracts/check-engine-doc.md).

The description of the language engine names files, functions, tables and
flags, and gives measured figures. Both go stale silently - a rename, a moved
score - so this tool checks them:

  --names     every backticked name exists in the repository; the overview
              is within its budget; there is one diagram. Every push. The
              names of docs/ENGINE-CLI.md too (spec 038), which has no
              overview or diagram to keep.
  --figures   every marked figure matches its record. The release checks,
              after the suites have run.
  --self-test the tool's own cases, on fixture documents.

Names are what the document puts in backticks, checked by shape:
  a path (has '/' or a known extension)       in `git ls-files` (a bare file
                                              name matches the end of a path)
  a qualified name (A.b, A::b, A::B::c)       its first and last parts are
                                              both words of one file
  a bare identifier (word_at, UniDicUnknown)  a word somewhere in the code
  a flag (--json)                             in src/kaiwa_cli's sources, or
                                              its name quoted there (a verb's
                                              option: "readings"); --help is
                                              CLI11's own
  a CMake option (-DNAME=...)                 NAME in a CMakeLists.txt
  a command (has spaces)                      its paths as above, its flags
                                              in the program it runs: the
                                              Python tool it names, or
                                              kaiwa_cli; after kaiwa_cli, its
                                              subcommands (dict make-corpus)
                                              quoted in the CLI's sources
Non-ASCII tokens (Japanese text) and anything else are not names. A line
carrying <!-- names: skip --> is not checked; the skips are counted.
"Code" is the repository without specs/ and docs/, so a name cannot be
proved by the documents that mention it.

Figures are a number followed by <!-- fig <name> -->, or a dated record
<!-- rec "<text>" --> whose text must appear in tests/data/grammar/README.md.
A fig name resolves through, in order:
  <results>/figures.json        written by the suites (external_cases.lua,
                                test_word_boundaries.lua)
  <results>/mecab-reference.lua mecab.gsd.f1, mecab.gsd.exact, mecab.gsdluw.f1,
                                mecab.gsdluw.exact (tools/mecab_reference.py)
  tests/data/grammar/lavrentiev.lua  corpus.families.covered, .total,
                                corpus.patterns.covered, .total
It matches at the precision written: 99.01 matches 99.0064. A figure whose
source is absent on this machine is "not measured here", not a failure.

Exit: 0 clean, 1 something is wrong, 2 the document is missing.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(ROOT, "docs", "ENGINE.md")
CLI_DOC = os.path.join(ROOT, "docs", "ENGINE-CLI.md")
RESULTS = os.path.join(ROOT, "tests", "data", "grammar", "third_party", "results")
README = os.path.join(ROOT, "tests", "data", "grammar", "README.md")
CORPUS = os.path.join(ROOT, "tests", "data", "grammar", "lavrentiev.lua")
CLI = os.path.join(ROOT, "src", "kaiwa_cli")
OVERVIEW_WORDS = 650
EXTENSIONS = (".lua", ".cc", ".hh", ".h", ".py", ".md", ".cmd", ".yml", ".yaml", ".txt", ".json", ".sh", ".lang",
              ".cmake", ".iss", ".in", ".def")

INLINE = re.compile(r"`([^`\n]+)`")
QUALIFIED = re.compile(r"^[A-Za-z_]\w*(?:(?:\.|::)[A-Za-z_]\w*)+(?:\(\))?$")
IDENT = re.compile(r"^[A-Za-z_]\w*(?:\(\))?$")
FIG = re.compile(r"(\d[\d,]*(?:\.\d+)?)[^\d<]{0,12}?<!-- fig ([\w.]+) -->")
REC = re.compile(r'<!-- rec "([^"]+)" -->')
SKIP = "<!-- names: skip -->"


class Repo:
    """Lookups in the code, cached: tracked files and whole-word searches."""

    def __init__(self, root):
        self.root = root
        out = subprocess.run(["git", "ls-files"], cwd=root, capture_output=True, text=True, encoding="utf-8",
                             check=True).stdout
        self.files = [f for f in out.splitlines() if f]
        self.file_set = set(self.files)
        self._grep = {}

    def has_path(self, path):
        path = path.strip().rstrip("/")
        if path in self.file_set:
            return True
        if any(f.startswith(path + "/") or ("/" + path + "/") in ("/" + f) for f in self.files):
            return True  # a directory, from the root or partway down
        return any(f.endswith("/" + path) for f in self.files)

    def files_with_word(self, word):
        if word not in self._grep:
            # Not this tool: its own fixtures name things that do not exist.
            out = subprocess.run(["git", "grep", "-l", "-w", "-F", "-e", word, "--", ".", ":!specs", ":!docs",
                                  ":!tools/check_engine_doc.py"],
                                 cwd=self.root, capture_output=True, text=True, encoding="utf-8")
            self._grep[word] = set(out.stdout.splitlines())
        return self._grep[word]


def rel(path):
    """@p path relative to the repository, or as given when it is elsewhere."""
    try:
        return os.path.relpath(path, ROOT).replace("\\", "/")
    except ValueError:  # another drive
        return path


def looks_like_path(token):
    return "/" in token or token.lower().endswith(EXTENSIONS)


def check_name(repo, token, cli_text):
    """None when @p token resolves (or is not a name), else why not."""
    token = token.strip()
    if not token or not token.isascii():
        return None
    if " " in token:
        # A tool's flags are the tool's: `tools/check_engine_cli.py --schema`.
        tool = next((w for w in token.split() if w.endswith(".py") and repo.has_path(w)), None)
        flags_text = open(os.path.join(ROOT, tool), encoding="utf-8").read() if tool else cli_text
        whys = []
        words = token.split()
        if not tool and words[0] in ("kaiwa_cli", "kaiwa_cli.exe"):
            # The subcommands: each plain word after the program, until the
            # first that is not one (a text, a <placeholder>, a flag).
            for word in words[1:]:
                if not re.fullmatch(r"[a-z][a-z-]*", word):
                    break
                if f'"{word}"' not in cli_text:
                    whys.append(f"{word}: no such command in {rel(CLI)}")
        for word in words:
            if word.startswith("--"):
                why = check_name(repo, word, flags_text)
            elif looks_like_path(word) and not word.startswith(("-", "<", "[")):
                why = check_name(repo, word, cli_text)
            else:
                why = None
            if why:
                whys.append(f"{word}: {why}")
        return "; ".join(whys) or None
    if token.startswith("--"):
        flag = re.match(r"--[\w-]+", token).group(0)
        if flag == "--help" or flag in cli_text or f'"{flag[2:]}"' in cli_text:
            return None
        return "no such flag"
    if token.startswith("-D"):
        name = re.match(r"-D(\w+)", token)
        if not name:
            return None
        return None if any(f.endswith("CMakeLists.txt") for f in repo.files_with_word(name.group(1))) \
            else "no such CMake option"
    if looks_like_path(token) and not QUALIFIED.match(token.replace("/", "_")):
        return None if repo.has_path(token) else "no such file"
    if looks_like_path(token):
        return None if repo.has_path(token) else "no such file"
    if QUALIFIED.match(token):
        parts = re.split(r"\.|::", token.replace("()", ""))
        first, last = parts[0], parts[-1]
        together = repo.files_with_word(first) & repo.files_with_word(last)
        return None if together else f"{first} and {last} are not in one file"
    if IDENT.match(token):
        return None if repo.files_with_word(token.replace("()", "")) else "no such name in the code"
    return None


def sections(lines):
    """(heading, first line index, end line index) of each ## section."""
    heads = [(i, l[3:].strip()) for i, l in enumerate(lines) if l.startswith("## ")]
    return [(h, i, heads[n + 1][0] if n + 1 < len(heads) else len(lines)) for n, (i, h) in enumerate(heads)]


def prose(lines):
    """The lines outside fenced blocks, with HTML comments removed."""
    out, fenced = [], False
    for line in lines:
        if line.lstrip().startswith("```"):
            fenced = not fenced
            continue
        if not fenced:
            out.append(re.sub(r"<!--.*?-->", "", line))
    return out


def cli_sources():
    """The command line's sources as one text: where its flags are."""
    return "\n".join(open(os.path.join(CLI, name), encoding="utf-8").read()
                     for name in sorted(os.listdir(CLI)) if name.endswith((".cc", ".hh")))


def check_names(doc_path, repo, out=print, structure=True):
    """The names of @p doc_path; with @p structure, the overview's budget and
    the one diagram too (docs/ENGINE.md's)."""
    if not os.path.exists(doc_path):
        out(f"{doc_path}: missing")
        return 2
    lines = open(doc_path, encoding="utf-8").read().splitlines()
    cli_text = cli_sources()
    shown = rel(doc_path)
    misses = skips = names = 0
    fenced = False
    for number, line in enumerate(lines, 1):
        if line.lstrip().startswith("```"):
            fenced = not fenced
            continue
        if fenced:
            continue
        if SKIP in line:
            skips += 1
            continue
        for token in INLINE.findall(line):
            names += 1
            why = check_name(repo, token, cli_text)
            if why:
                misses += 1
                out(f"{shown}:{number}: {token}: {why}")
    if not structure:
        out(f"{shown}: names: {names} checked, {misses} wrong, {skips} line(s) skipped")
        return 1 if misses else 0
    overview = next(((i, e) for h, i, e in sections(lines) if h.lower().startswith("overview")), None)
    if overview is None:
        out(f"{shown}: no Overview section")
        misses += 1
    else:
        words = sum(len(l.split()) for l in prose(lines[overview[0] + 1:overview[1]]))
        out(f"overview: {words} words (at most {OVERVIEW_WORDS})")
        if words > OVERVIEW_WORDS:
            misses += 1
            out(f"{shown}: the overview is {words} words, over {OVERVIEW_WORDS}")
    diagrams = sum(1 for l in lines if l.strip() == "```mermaid")
    if diagrams != 1:
        misses += 1
        out(f"{shown}: {diagrams} mermaid diagrams, not one")
    out(f"names: {names} checked, {misses} wrong, {skips} line(s) skipped")
    return 1 if misses else 0


def read_figures(results, corpus_file):
    """Every figure name this machine can resolve, to its value."""
    values = {}
    path = os.path.join(results, "figures.json")
    if os.path.exists(path):
        values.update(json.load(open(path, encoding="utf-8")))
    ref = os.path.join(results, "mecab-reference.lua")
    if os.path.exists(ref):
        text = open(ref, encoding="utf-8").read()
        for key in ("gsd", "gsdluw"):
            m = re.search(key + r" = \{[^}]*?f1 = ([\d.]+), exact = (\d+)\}", text)
            if m:
                values[f"mecab.{key}.f1"] = float(m.group(1))
                values[f"mecab.{key}.exact"] = int(m.group(2))
    if os.path.exists(corpus_file):
        # The corpus file's two lists, families then patterns, each entry
        # with its recorded coverage (tools/grammar_corpus.py record).
        text = open(corpus_file, encoding="utf-8").read()
        split = text.find("\n  patterns = {")
        for part, body in (("families", text[:split] if split >= 0 else text), ("patterns", text[split:] if split >= 0 else "")):
            statuses = re.findall(r'coverage = \{status = "(\w+)"', body)
            values[f"corpus.{part}.total"] = len(statuses)
            values[f"corpus.{part}.covered"] = statuses.count("covered")
    return values


def check_figures(doc_path, results, readme, corpus_file, out=print):
    if not os.path.exists(doc_path):
        out(f"{doc_path}: missing")
        return 2
    text = open(doc_path, encoding="utf-8").read()
    record = open(readme, encoding="utf-8").read() if os.path.exists(readme) else ""
    values = read_figures(results, corpus_file)
    wrong = measured = absent = 0
    for written, name in FIG.findall(text):
        number = written.replace(",", "")
        places = len(number.split(".")[1]) if "." in number else 0
        if name not in values:
            absent += 1
            out(f"{name}: not measured here")
            continue
        measured += 1
        found = values[name]
        if round(float(found), places) == float(number):
            out(f"{name}: {written} = {found}")
        else:
            wrong += 1
            out(f"{name}: {written} != {found}")
    for rec in REC.findall(text):
        if rec in record:
            out(f'rec "{rec}": in the record')
        else:
            wrong += 1
            out(f'rec "{rec}": not in {rel(readme)}')
    out(f"figures: {measured} compared, {wrong} wrong, {absent} not measured here")
    return 1 if wrong else 0


def self_test():
    """The tool's own cases (research R6). Exit 0 when each gives what it should."""
    repo = Repo(ROOT)
    failures = []

    def expect(label, code, wanted, lines, needle=None):
        joined = "\n".join(lines)
        if code != wanted or (needle and needle not in joined):
            failures.append(f"{label}: exit {code} (wanted {wanted})" + (f", no '{needle}'" if needle else "")
                            + "\n    " + joined.replace("\n", "\n    "))

    overview = "## Overview\n\nA short overview.\n\n```mermaid\nflowchart LR\n  a --> b\n```\n\n"
    with tempfile.TemporaryDirectory() as tmp:
        def doc(body, name="doc.md"):
            path = os.path.join(tmp, name)
            open(path, "w", encoding="utf-8").write(body)
            return path

        def run_names(path):
            lines = []
            return check_names(path, repo, lines.append), lines

        good = doc(overview + "## Words\n\n`tools/check_lang.py`, `Stemmer.segment`, `word_at`, "
                   "`kaiwa_cli split --json 彼が来たら`, `Grammar::Lemmatizer`, `kaiwa_cli dict derive-joins`, "
                   "`-DKAIWA_LENS_WITH_APP=OFF`, `stemmer.lua`, `来た`.\n")
        code, lines = run_names(good)
        expect("a correct document", code, 0, lines)

        for label, token, needle in (("a missing path", "src/no/such_file.cc", "no such file"),
                                     ("a function that does not exist", "Stemmer.noSuchFunctionAnywhere",
                                      "not in one file"),
                                     ("a misspelt flag", "--tokenise", "no such flag"),
                                     ("a misspelt flag in a command", "kaiwa_cli --tokenise x", "no such flag"),
                                     ("a misspelt command", "kaiwa_cli dict make-corpse x", "no such command"),
                                     ("a bare name that does not exist", "noSuchIdentifierAnywhere",
                                      "no such name")):
            code, lines = run_names(doc(overview + f"## Words\n\n`{token}`\n"))
            expect(label, code, 1, lines, needle)

        # A verb's option is a flag by its quoted name; --help is CLI11's.
        code, lines = run_names(doc(overview + "## Words\n\n`kaiwa_cli analyze --readings 8000`, "
                                    "`kaiwa_cli lemma --help`.\n"))
        expect("a verb's option and --help", code, 0, lines)
        # The command line's page: names only, no overview or diagram owed.
        lines = []
        code = check_names(doc("## Verbs\n\n`--json`, `Segmenter::words`.\n", "cli.md"), repo, lines.append,
                           structure=False)
        expect("a page of names only", code, 0, lines)
        # A tool's flag is checked in the tool.
        code, lines = run_names(doc(overview + "## Words\n\n`tools/check_lang.py --self-test`.\n"))
        expect("a tool's own flag", code, 0, lines)
        code, lines = run_names(doc(overview + "## Words\n\n`tools/check_lang.py --no-such-flag-here`.\n"))
        expect("a flag the tool does not have", code, 1, lines, "no such flag")

        code, lines = run_names(doc(overview + "## Words\n\n`src/no/such_file.cc` <!-- names: skip -->\n"))
        expect("a skipped line", code, 0, lines, "1 line(s) skipped")
        code, lines = run_names(doc("## Overview\n\n" + "word " * 700 + "\n\n```mermaid\nflowchart LR\n```\n"))
        expect("an overview of 700 words", code, 1, lines, "over 650")
        code, lines = run_names(doc("## Overview\n\nShort.\n"))
        expect("no diagram", code, 1, lines, "0 mermaid diagrams")
        code, lines = check_names(os.path.join(tmp, "absent.md"), repo, lambda s: None), []
        expect("a missing document", code, 2, lines)

        results = os.path.join(tmp, "results")
        os.makedirs(results)
        json.dump({"boundaries.analyser.f1": 99.0064, "cases.yomitan.passed": 1330},
                  open(os.path.join(results, "figures.json"), "w", encoding="utf-8"))
        readme = os.path.join(tmp, "README.md")
        open(readme, "w", encoding="utf-8").write("Speed: 1.01x over five pairs.\n")
        corpus = os.path.join(tmp, "corpus.lua")
        open(corpus, "w", encoding="utf-8").write(
            'families = {\ncoverage = {status = "covered"}\ncoverage = {status = "partial"}\n'
            '  patterns = {\ncoverage = {status = "covered"}\n')

        def run_figures(body):
            lines = []
            return check_figures(doc(body, "fig.md"), results, readme, corpus, lines.append), lines

        code, lines = run_figures("99.01 <!-- fig boundaries.analyser.f1 --> and 1,330 <!-- fig cases.yomitan.passed -->"
                                  ", at 1.01x <!-- rec \"1.01x\" -->\n")
        expect("figures that match", code, 0, lines, "cases.yomitan.passed: 1,330 = 1330")
        code, lines = run_figures("1 <!-- fig corpus.families.covered --> of 2 <!-- fig corpus.families.total -->"
                                  ", patterns 1 <!-- fig corpus.patterns.covered -->\n")
        expect("the corpus statuses", code, 0, lines)
        code, lines = run_figures("99.02 <!-- fig boundaries.analyser.f1 -->\n")
        expect("a changed figure", code, 1, lines, "99.02 != 99.0064")
        code, lines = run_figures("98.88 <!-- fig mecab.gsd.f1 -->\n")
        expect("an absent source", code, 0, lines, "not measured here")
        code, lines = run_figures('<!-- rec "1.20x" -->\n')
        expect("a record not in the README", code, 1, lines, "not in")

    for failure in failures:
        print("FAIL " + failure)
    print(f"self-test: {'all cases as expected' if not failures else str(len(failures)) + ' case(s) wrong'}")
    return 1 if failures else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--names", action="store_true")
    parser.add_argument("--figures", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--doc", default=DOC)
    parser.add_argument("--results", default=RESULTS)
    args = parser.parse_args()
    if not (args.names or args.figures or args.self_test):
        parser.error("say --names, --figures or --self-test")
    code = 0
    if args.self_test:
        code = max(code, self_test())
    if args.names:
        repo = Repo(ROOT)
        code = max(code, check_names(args.doc, repo))
        if args.doc == DOC:
            code = max(code, check_names(CLI_DOC, repo, structure=False))
    if args.figures:
        code = max(code, check_figures(args.doc, args.results, README, CORPUS))
    return code


if __name__ == "__main__":
    sys.exit(main())
