#!/usr/bin/env python3
"""Print one version's entry from RELEASE-NOTES.md, as Markdown.

The GitHub release (.github/workflows/release.yml) carries the same words
the application shows after it updates, so they come from the one file both
read (RELEASE-NOTES.md, "Format, because a parser reads it too"):

    python tools/release_notes_entry.py 0.70.45            # the bullets
    python tools/release_notes_entry.py 0.70.45 --headline # the headline only

Exit 1, with the reason on stderr, when the version has no entry or its entry
has no changes under it: a release body that is empty looks deliberate.
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADING = re.compile(r"^##\s+(\S+)\s*(?:[—–-]\s*(.*))?$")


def entry(text: str, version: str) -> tuple[str, list[str]] | None:
    """(headline, lines) of @p version's entry, or None when there is none.

    Lines are the entry's changes as written: a "- " line starts one, an
    indented line under it continues it. Anything else is for people reading
    the file and is left out, as the application leaves it out.
    """
    lines = text.splitlines()
    for i, line in enumerate(lines):
        m = HEADING.match(line)
        if not m or m.group(1) != version:
            continue
        headline = (m.group(2) or "").strip()
        body: list[str] = []
        for following in lines[i + 1:]:
            if following.startswith("## "):
                break
            if following.startswith("- "):
                body.append(following)
            elif body and following.startswith((" ", "\t")) and following.strip():
                body.append(following)
        return headline, body
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version")
    parser.add_argument("--headline", action="store_true", help="print the headline only")
    parser.add_argument("--notes", default=str(ROOT / "RELEASE-NOTES.md"), help=argparse.SUPPRESS)
    args = parser.parse_args()

    found = entry(Path(args.notes).read_text(encoding="utf-8"), args.version)
    if found is None:
        print(f"release_notes_entry: RELEASE-NOTES.md has no '## {args.version}' entry", file=sys.stderr)
        return 1
    headline, body = found
    if not body:
        print(f"release_notes_entry: '## {args.version}' has a heading and no changes under it", file=sys.stderr)
        return 1
    if args.headline:
        print(headline)
    else:
        print("\n".join(body))
    return 0


if __name__ == "__main__":
    sys.exit(main())
