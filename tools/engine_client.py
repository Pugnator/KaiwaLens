#!/usr/bin/env python3
"""A client of `kaiwa_cli serve` (spec 038, docs/ENGINE-CLI.md).

Another program starts one engine and keeps it: one request a line in, one
answer a line out. The Engine class below is the whole client; copy it.

  py -3 tools/engine_client.py --self-test   asks version, split and lemma,
                                             prints the answers; exit 0 when
                                             all three are answered

KAIWA_CLI names the program (default: build/bin/kaiwa_cli, .exe on Windows).
"""
import json
import os
import subprocess
import sys


class Engine:
    """One `kaiwa_cli serve`, asked one request at a time."""

    def __init__(self, program="kaiwa_cli", *arguments):
        self.process = subprocess.Popen([program, "serve", *arguments], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, encoding="utf-8")
        self.last_id = 0

    def ask(self, do, text="", **options):
        """The answer to one request: a dict, ok or not (docs/ENGINE-CLI.md)."""
        self.last_id += 1
        request = {"do": do, "text": text, "id": self.last_id, "options": options}
        self.process.stdin.write(json.dumps(request, ensure_ascii=False) + "\n")
        self.process.stdin.flush()
        answer = json.loads(self.process.stdout.readline())
        assert answer.get("id") == self.last_id, answer
        return answer

    def close(self):
        """Ends the engine: it exits 0 when its input ends."""
        self.process.stdin.close()
        return self.process.wait()


def self_test():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    program = os.environ.get("KAIWA_CLI") or os.path.join(root, "build", "bin",
                                                          "kaiwa_cli.exe" if os.name == "nt" else "kaiwa_cli")
    sys.stdout.reconfigure(encoding="utf-8")
    engine = Engine(program)
    answered = 0
    for do, text in (("version", ""), ("split", "勉強しています"), ("lemma", "来させる")):
        answer = engine.ask(do, text)
        print(json.dumps(answer, ensure_ascii=False))
        answered += 1 if answer.get("ok") else 0
    code = engine.close()
    print(f"engine_client: {answered} of 3 answered, the engine exited {code}")
    return 0 if answered == 3 and code == 0 else 1


if __name__ == "__main__":
    if sys.argv[1:] != ["--self-test"]:
        sys.exit(__doc__)
    sys.exit(self_test())
