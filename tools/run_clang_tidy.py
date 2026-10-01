#!/usr/bin/env python3
"""clang-tidy over in-house code, as CI runs it.

    python3 tools/run_clang_tidy.py -p build [-j N] [--allow CHECK ...]

The checks are the repository's .clang-tidy files. The files are every
in-house .cc/.cpp in the compile database (build with
-DCMAKE_EXPORT_COMPILE_COMMANDS=ON first; generated headers must exist).
Vendored code is left out, and so are findings reported in vendored
headers. Exit status 1 when anything is found, other than the checks named
with --allow: those are listed but do not fail (a finding waiting on a
decision, not forgotten).
"""
import argparse
import collections
import concurrent.futures
import json
import os
import posixpath
import re
import subprocess
import sys

VENDORED = ("src/kaiwa_app/imgui/", "src/kaiwa_app/imgui_test_engine/", "src/kaiwa_app/glfw/",
            "src/kaiwa_app/glad/", "src/kaiwa_app/readerwriterqueue/", "src/kaiwa_cli/CLI11/",
            "tests/googletest/", "externals/")
FINDING = re.compile(r"^(?P<path>.+?):(?P<line>\d+):(?P<col>\d+): (?:warning|error): (?P<msg>.*) \[(?P<checks>[^\]]+)\]$")


def in_house(rel):
    return rel.startswith(("src/", "tests/")) and not rel.startswith(VENDORED)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("-p", dest="build", required=True, help="build directory with compile_commands.json")
    parser.add_argument("-j", dest="jobs", type=int, default=os.cpu_count() or 2)
    parser.add_argument("--allow", action="append", default=[], help="a check that is reported but does not fail")
    parser.add_argument("--clang-tidy", default="clang-tidy")
    parser.add_argument("--only", metavar="DIR", action="append", default=[],
                        help="only files under this directory (repository-relative); repeatable")
    args = parser.parse_args()

    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    with open(os.path.join(args.build, "compile_commands.json"), encoding="utf-8") as db:
        entries = json.load(db)
    def rel(path):
        return os.path.relpath(path, root).replace(os.sep, "/")

    # Objective-C++ too (.mm): the Mac's platform layer (spec 032 T036).
    files = sorted({e["file"] for e in entries
                    if e["file"].endswith((".cc", ".cpp", ".mm"))
                    and in_house(rel(e["file"]))
                    and (not args.only or any(rel(e["file"]).startswith(d.rstrip("/") + "/") for d in args.only))})
    print(f"clang-tidy: {len(files)} in-house files, {args.jobs} at a time", flush=True)

    def run(path):
        done = subprocess.run([args.clang_tidy, "-p", args.build, "--quiet", path],
                              capture_output=True, text=True, check=False)
        return done.stdout

    findings = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for output in pool.map(run, files):
            for line in output.splitlines():
                m = FINDING.match(line.strip())
                if not m:
                    continue
                rel = posixpath.normpath(os.path.relpath(m["path"], root).replace(os.sep, "/"))
                if not in_house(rel):
                    continue
                for check in m["checks"].split(","):
                    findings.setdefault((rel, int(m["line"]), check), m["msg"])

    by_check = collections.Counter(check for (_, _, check) in findings)
    failing = 0
    for (rel, line, check), msg in sorted(findings.items()):
        allowed = check in args.allow
        failing += 0 if allowed else 1
        print(f"{rel}:{line}: {'allowed' if allowed else 'error'}: {msg} [{check}]")
    print("\nclang-tidy findings by check:")
    for check, n in by_check.most_common():
        print(f"  {n:5d}  {check}{'  (allowed)' if check in args.allow else ''}")
    print(f"clang-tidy: {failing} failing, {len(findings) - failing} allowed")
    return 1 if failing else 0


if __name__ == "__main__":
    sys.exit(main())
