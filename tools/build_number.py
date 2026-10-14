#!/usr/bin/env python3
"""The build number, from git tags.

A released build is the annotated tag `v<major>.<minor>.<n>` on the commit
it was built from: v0.70.46. The tags are the one record of what was built;
`<major>.<minor>` is src/kaiwa_core/VERSION.txt. Numbers only go up: the next
build is the highest tagged number of this VERSION.txt plus one, a number
given by hand must be above it, and a tag is never moved or reused.

    py -3 tools/build_number.py latest       # 46, or nothing before the first
    py -3 tools/build_number.py next         # 47
    py -3 tools/build_number.py next 50      # 50; refused if 50 <= 46
    py -3 tools/build_number.py tag 47       # tag HEAD v0.70.47 and push it

tools/release_upload.cmd tags and pushes the number before it builds, so a build
that fails later has still spent it: numbers are cheap, and a version that
was ever built is never handed out twice. The one exception is a release
resumed on the commit it was tagged on: the latest number may be given again
while its tag is on HEAD, since the same commit makes the same version.
Pushing a tag publishes nothing (no workflow starts on one; release.yml runs
by hand).
"""
from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def base() -> str:
    """major.minor, from VERSION.txt."""
    return (ROOT / "src/kaiwa_core/VERSION.txt").read_text(encoding="utf-8").split()[0].strip()


def git(*args: str) -> str:
    return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True, check=True).stdout


def tagged() -> list[int]:
    """Every build number tagged for this VERSION.txt, ascending."""
    prefix = f"v{base()}."
    numbers = []
    for tag in git("tag", "--list", f"{prefix}*").split():
        rest = tag[len(prefix):]
        if re.fullmatch(r"[0-9]+", rest):
            numbers.append(int(rest))
    return sorted(numbers)


def latest() -> int | None:
    numbers = tagged()
    return numbers[-1] if numbers else None


def tag_on_head(number: int) -> bool:
    """v<base>.<number> exists and names HEAD's commit."""
    name = f"v{base()}.{number}"
    try:
        return git("rev-list", "-n", "1", name).strip() == git("rev-parse", "HEAD").strip()
    except subprocess.CalledProcessError:
        return False


def next_number(given: str | int | None = None) -> int:
    """The number the next build takes: given, if above every tagged one,
    or the latest again to resume a release on the commit it was tagged on."""
    last = latest()
    if given is None or str(given) == "":
        return (last or 0) + 1
    if not re.fullmatch(r"[0-9]+", str(given)):
        raise ValueError(f"build number {given!r} is not a number")
    number = int(given)
    if last is not None and number == last and tag_on_head(number):
        return number
    if last is not None and number <= last:
        raise ValueError(f"build number {number} is not above v{base()}.{last}: numbers only go up")
    return number


def tag(number: int) -> str:
    """Tag HEAD v<base>.<number> and push the tag. Refuses a number not above the latest."""
    number = next_number(number)
    name = f"v{base()}.{number}"
    if not tag_on_head(number):
        git("tag", "-a", name, "-m", f"KaiwaLens {base()}.{number}")
    # Pushed even when it was already here: a run that tagged but could not
    # push is resumed by pushing.
    git("push", "-q", "origin", name)
    return name


def main(argv: list[str]) -> int:
    if not argv or argv[0] not in ("latest", "next", "tag"):
        print(__doc__.strip().splitlines()[0], file=sys.stderr)
        print("usage: build_number.py latest | next [N] | tag N", file=sys.stderr)
        return 2
    try:
        if argv[0] == "latest":
            last = latest()
            if last is not None:
                print(last)
        elif argv[0] == "next":
            print(next_number(argv[1] if len(argv) > 1 else None))
        else:
            if len(argv) < 2:
                print("tag needs the number", file=sys.stderr)
                return 2
            print(tag(int(argv[1])))
    except (ValueError, subprocess.CalledProcessError) as e:
        detail = e.stderr.strip() if isinstance(e, subprocess.CalledProcessError) and e.stderr else str(e)
        print(f"build_number: {detail}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
