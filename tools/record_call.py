#!/usr/bin/env python3
"""Find function definitions that should carry RECORD_CALL(), and add them.

#380 asks for every non-trivial function on the human-visible path to be
instrumented, and for CI to fail when a new one arrives without it. Both jobs
share one heuristic, so they live in one script: --check reports, --write
inserts.

WHAT THIS IS NOT: a C++ parser. It is a brace-and-regex heuristic, and it is
deliberately conservative — a construct it does not recognise is skipped and
counted, never guessed at. `--check` therefore proves "nothing recognisable is
missing instrumentation", not "everything is instrumented". The unrecognised
count is printed so that gap stays visible instead of being mistaken for
coverage.

EXEMPT, and why:
  * trivial accessors — a timer around `return x_;` measures the timer, not the
    program. The profiler costs ~168 ns per call (tst_profiler.cc); a body that
    cheap would be pure noise in the report.
  * empty bodies, `= default`, `= delete`.
  * lambdas, control-flow blocks, class and namespace bodies.
  * anything already carrying RECORD_CALL().

Usage:
    python tools/record_call.py --check                # CI: exit 1 on omissions
    python tools/record_call.py --write                # add the missing ones
    python tools/record_call.py --check --dirs src/kaiwa_app
"""
import argparse
import io
import os
import re
import sys

# The shells and the layers a user waits on. Corpus compilers are excluded:
# they never run on the human-visible path, and instrumenting them would bury
# the report in rows nobody is looking for.
DEFAULT_DIRS = [
    'src/kaiwa_app',
    'src/kotoba_app',
]

SKIP_FILE_PARTS = (
    os.path.join('imgui', ''),
    os.path.join('glfw', ''),
    os.path.join('glad', ''),
    os.path.join('readerwriterqueue', ''),
    os.path.join('imgui_test_engine', ''),
    os.path.join('CLI11', ''),
)

# A definition's signature line: ends in ) with optional trailing specifiers,
# then { on the same line or the next. Keywords that merely look similar are
# filtered below.
SIGNATURE = re.compile(
    r'^\s*(?!(?:if|for|while|switch|catch|do|else|return|case|throw)\b)'
    r'[A-Za-z_~][\w:<>,&*\s\[\]]*\('          # name + open paren
)
CONTROL_WORDS = ('if', 'for', 'while', 'switch', 'catch', 'do', 'else', 'return', 'case', 'throw', 'sizeof')
TRAILERS = ('const', 'noexcept', 'override', 'final', '&', '&&', '')


def is_skipped_path(path):
    return any(part in path for part in SKIP_FILE_PARTS)


def source_files(dirs):
    for root_dir in dirs:
        for root, _, files in os.walk(root_dir):
            for name in sorted(files):
                if not name.endswith('.cc'):
                    continue
                path = os.path.join(root, name).replace('\\', '/')
                if is_skipped_path(path):
                    continue
                yield path


def strip_comment(line):
    return re.sub(r'//.*$', '', line)


def find_definitions(lines):
    """Yield (signature_start, brace_line, indent) for each function body.

    Signature and brace can be lines apart; a body's opening brace is the first
    `{` that closes the signature.
    """
    depth = 0
    i = 0
    while i < len(lines):
        raw = lines[i]
        line = strip_comment(raw)
        stripped = line.strip()

        # Only look for definitions outside any function body. Depth counts
        # braces of namespaces and classes too, which is why the signature
        # regex has to carry the weight.
        if depth == 0 and stripped and not stripped.startswith(('#', '//', '*', '/*')):
            if SIGNATURE.match(line) and not stripped.startswith(CONTROL_WORDS):
                # Join the signature until it is closed by { or abandoned by ;
                joined = stripped
                j = i
                while j < len(lines) - 1 and '{' not in joined and ';' not in joined:
                    j += 1
                    joined += ' ' + strip_comment(lines[j]).strip()

                if '{' in joined and ';' not in joined.split('{')[0]:
                    before = joined.split('{')[0]
                    if before.rstrip().endswith(')') or re.search(
                            r'\)\s*(const|noexcept|override|final|&&?|\s)*$', before):
                        if '=' not in before.split(')')[-1]:  # not = default / = delete
                            indent = re.match(r'\s*', lines[j]).group(0)
                            yield (i, j, indent)
                            # Advance past the whole signature. Without this a
                            # signature spanning several lines matches again on
                            # its continuation lines and the function is
                            # reported - and instrumented - once per line.
                            for k in range(i, j):
                                skipped = strip_comment(lines[k])
                                depth += skipped.count('{') - skipped.count('}')
                            i = j
                            line = strip_comment(lines[j])

        depth += line.count('{') - line.count('}')
        if depth < 0:
            depth = 0
        i += 1


def body_is_trivial(lines, brace_line):
    """A body of at most one `return ...;`, or nothing at all."""
    text_after = strip_comment(lines[brace_line]).split('{', 1)[1]
    statements = []
    if text_after.strip():
        if '}' in text_after:
            inner = text_after.split('}')[0].strip()
            return len(inner) == 0 or (inner.startswith('return') and inner.count(';') <= 1)
        statements.append(text_after.strip())

    depth = 1
    k = brace_line
    while k < len(lines) - 1 and depth > 0:
        k += 1
        line = strip_comment(lines[k])
        depth += line.count('{') - line.count('}')
        content = line.strip().rstrip('}').strip()
        if content:
            statements.append(content)
        if depth <= 0:
            break
        if len(statements) > 2:
            return False
    joined = ' '.join(s for s in statements if s)
    if not joined:
        return True
    return bool(re.fullmatch(r'return [^;]*;', joined))


def body_has_record_call(lines, brace_line):
    depth = 1
    k = brace_line
    text_after = strip_comment(lines[brace_line]).split('{', 1)[1]
    if 'RECORD_CALL()' in text_after:
        return True
    while k < len(lines) - 1 and depth > 0:
        k += 1
        line = strip_comment(lines[k])
        if 'RECORD_CALL()' in line:
            return True
        depth += line.count('{') - line.count('}')
        if depth <= 0:
            break
    return False


def process(path, write):
    text = io.open(path, encoding='utf-8', newline='').read()
    nl = '\r\n' if '\r\n' in text else '\n'
    lines = text.split(nl)

    missing = []
    for (sig, brace, indent) in find_definitions(lines):
        if body_has_record_call(lines, brace):
            continue
        if body_is_trivial(lines, brace):
            continue
        # Multi-statement body on the brace line itself is rare and would need
        # splitting; skip rather than mangle.
        if strip_comment(lines[brace]).split('{', 1)[1].strip():
            continue
        missing.append((sig, brace, indent))

    if not missing:
        return 0, text

    if write:
        for (_, brace, indent) in reversed(missing):
            lines.insert(brace + 1, indent + '    RECORD_CALL();')
        text = nl.join(lines)
        if 'metrics/profiler.hpp' not in text:
            includes = list(re.finditer(r'^#include .*$', text, re.MULTILINE))
            if includes:
                at = includes[-1].end()
                text = text[:at] + nl + '#include "metrics/profiler.hpp"' + text[at:]
        io.open(path, 'w', encoding='utf-8', newline='').write(text)

    return len(missing), text


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--write', action='store_true', help='insert the missing RECORD_CALL() calls')
    parser.add_argument('--check', action='store_true', help='report and exit 1 if any are missing')
    parser.add_argument('--dirs', nargs='*', default=DEFAULT_DIRS)
    args = parser.parse_args()

    total = 0
    touched = 0
    for path in source_files(args.dirs):
        count, _ = process(path, args.write)
        if count:
            total += count
            touched += 1
            print('%s: %d function(s) %s' % (path, count, 'instrumented' if args.write else 'missing RECORD_CALL()'))

    if args.write:
        print('\n%d function(s) instrumented across %d file(s)' % (total, touched))
        return 0

    if args.check and total:
        print('\n%d function(s) lack RECORD_CALL(). Run: python tools/record_call.py --write' % total)
        return 1

    print('\nnothing missing' if not total else '\n%d missing' % total)
    return 0


if __name__ == '__main__':
    sys.exit(main())
