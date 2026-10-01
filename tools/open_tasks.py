#!/usr/bin/env python3
"""Open tasks: what every older spec is still waiting for (spec 032 US1).

Lists every unchecked task in specs/0NN-*/tasks.md, from spec 010 to 031,
and says whose it is. A task line is `- [ ] T012 ...` or
`- [ ] **D001** ...`; its continuation lines (indented, up to the next task
or heading) belong to it. The kind comes from the markers in the task's
text:

  owner-decision  `*(owner` and the word "decision" in that note
  owner-check     `*(owner` otherwise: a check only the owner can make
  spec-032        `*(spec 032 T`: a task of spec 032 will close it
  unaccounted     neither: nobody can say what it waits for

Usage:
  python tools/open_tasks.py               every open task, grouped by spec
  python tools/open_tasks.py --spec 026    one spec
  python tools/open_tasks.py --check       exit 1 if any task is unaccounted
  python tools/open_tasks.py --self-test   the parser against known lines

The contract is specs/032-finish-open-specs/data-model.md, "Open task
disposition"; SC-001 is `--check` exiting 0.
"""

from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# Spec 032 closes the open tasks of 010 to 031 (FR-001); its own tasks are
# its own business, so the range stops before it.
FIRST_SPEC = 10
LAST_SPEC = 31

TASK_RE = re.compile(r"^- \[( |x|X)\] (?:\*\*)?([A-Z]\d{3})(?:\*\*)?\b")
OPEN_RE = re.compile(r"^- \[ \] ")
OWNER_RE = re.compile(r"\*\(owner\b[^)]*", re.IGNORECASE)
SPEC032_RE = re.compile(r"\*\(spec 032 T\d{3}")


@dataclass
class OpenTask:
    spec: str
    task: str
    kind: str
    line: int
    text: str


def kind_of(text: str) -> str:
    owner = OWNER_RE.search(text)
    if owner:
        return "owner-decision" if "decision" in owner.group(0).lower() else "owner-check"
    if SPEC032_RE.search(text):
        return "spec-032"
    return "unaccounted"


def parse(spec: str, lines: list[str]) -> list[OpenTask]:
    """Every unchecked task in one tasks.md, with its continuation lines."""
    tasks: list[OpenTask] = []
    current: list[str] | None = None
    start = 0
    task_id = ""

    def flush() -> None:
        if current is not None:
            text = " ".join(s.strip() for s in current)
            tasks.append(OpenTask(spec, task_id, kind_of(text), start, current[0].strip()))

    for number, raw in enumerate(lines, start=1):
        line = raw.rstrip("\r\n")
        match = TASK_RE.match(line)
        if match:
            flush()
            current = None
            if OPEN_RE.match(line):
                current, start, task_id = [line], number, match.group(2)
            continue
        if line.startswith("#") or (line and not line[0].isspace() and line.startswith("- [")):
            flush()
            current = None
            continue
        if current is not None and (line == "" or line[0].isspace()):
            current.append(line)
        elif current is not None:
            flush()
            current = None
    flush()
    return tasks


def spec_dirs() -> list[Path]:
    out = []
    for path in sorted((ROOT / "specs").glob("[0-9][0-9][0-9]-*")):
        number = int(path.name[:3])
        if FIRST_SPEC <= number <= LAST_SPEC and (path / "tasks.md").exists():
            out.append(path)
    return out


def collect(only: str | None = None) -> list[OpenTask]:
    tasks: list[OpenTask] = []
    for path in spec_dirs():
        spec = path.name[:3]
        if only and spec != only.zfill(3):
            continue
        lines = (path / "tasks.md").read_text(encoding="utf-8").splitlines()
        tasks.extend(parse(spec, lines))
    return tasks


def self_test() -> int:
    failures = 0

    def expect(name: str, ok: bool) -> None:
        nonlocal failures
        print(f"  {'ok  ' if ok else 'FAIL'} {name}")
        failures += 0 if ok else 1

    lines = [
        "## Phase 1",
        "- [x] T001 done long ago",
        "- [ ] T002 an owner's check *(owner: on the laptop)*",
        "- [ ] T003 waits on spec 032",
        "  *(spec 032 T016)*",
        "- [ ] **D001** nobody knows",
        "  - a sub-bullet of D001",
        "- [ ] T004 a choice *(owner: decision on continuative stems)*",
        "",
        "**Checkpoint**: not a task",
        "- [ ] T005 after a checkpoint",
    ]
    tasks = {t.task: t for t in parse("999", lines)}
    expect("a done task is not listed", "T001" not in tasks)
    expect("an owner's check", tasks.get("T002") and tasks["T002"].kind == "owner-check")
    expect("a marker on a continuation line counts", tasks.get("T003") and tasks["T003"].kind == "spec-032")
    expect("a bold-ID task is read", tasks.get("D001") and tasks["D001"].kind == "unaccounted")
    expect("an owner's decision", tasks.get("T004") and tasks["T004"].kind == "owner-decision")
    expect("a task after a checkpoint is read", tasks.get("T005") and tasks["T005"].kind == "unaccounted")
    expect("five open tasks", len(tasks) == 5)
    print("self-test:", "passed" if failures == 0 else f"{failures} failed")
    return 1 if failures else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--spec", metavar="NNN")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()

    if args.self_test:
        return self_test()

    tasks = collect(args.spec)
    unaccounted = [t for t in tasks if t.kind == "unaccounted"]
    if args.check:
        for t in unaccounted:
            print(f"unaccounted  specs/{t.spec} {t.task} (line {t.line}): {t.text[:110]}")
        print(f"{len(tasks)} open tasks, {len(unaccounted)} unaccounted")
        return 1 if unaccounted else 0

    spec = None
    for t in tasks:
        if t.spec != spec:
            spec = t.spec
            print(f"\nspec {spec}")
        print(f"  {t.task:5} {t.kind:15} {t.text[:100]}")
    counts: dict[str, int] = {}
    for t in tasks:
        counts[t.kind] = counts.get(t.kind, 0) + 1
    print("\n" + ", ".join(f"{k} {v}" for k, v in sorted(counts.items())) + f"; {len(tasks)} open")
    return 0


if __name__ == "__main__":
    sys.exit(main())
