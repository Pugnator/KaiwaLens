#!/usr/bin/env python3
"""Interface languages: the build check (spec 024).

Every piece of text KaiwaLens shows goes through one lookup by phrase key,
in files under src/kaiwa_app/lang/<code>/<area>.lang. This script is what
keeps that true, and what tells a translator and a reviewer exactly what is
left. The contract is specs/024-ui-localization/contracts/check-lang.md;
the file format is contracts/lang-file.md.

It fails the build on anything BROKEN, in any language:

   1 parse          a file the program would misread
   2 keys-exist     a key a screen asks for that English does not have
   3 placeholders   a translation that drops or invents a {value}
   4 plurals        a phrase that is plural in one language, plain in another
   5 characters     a character no loaded font can draw
   6 bypass         interface text written straight into an interface call
   7 format         a translation passed where ImGui reads a printf format
   8 terms          a word the language's own terms table bans
   9 no-japanese    Japanese in the lookup (it is content, never looked up)
  10 formatting     interface text built with std::format, printf or '+'
  11 orphans        a translation of a key English no longer has

It never fails on anything UNFINISHED. A language that is missing phrases,
has phrases translated from English that has since changed ("stale"), or
has areas no fluent speaker has marked reviewed is a draft: the program
does not offer it (research R19), and --status says why.

Usage:
  python tools/check_lang.py                   every check
  python tools/check_lang.py --report          also list each language's missing and stale keys
  python tools/check_lang.py --review ru       what a Russian reviewer must look at, area by area
  python tools/check_lang.py --sync ru         add "# en:" lines and stubs for missing phrases
  python tools/check_lang.py --status          released / draft, per language
  python tools/check_lang.py --require-complete ru   fail unless Russian is released
  python tools/check_lang.py --self-test       the checks against their own cases
  python tools/check_lang.py --write-baseline  record today's bypasses (conversion period only)

Exit 0 when every check passes, 1 on a failure, 2 when it cannot run.
"""

from __future__ import annotations

import argparse
import re
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LANG_DIR = ROOT / "src" / "kaiwa_app" / "lang"
SRC_DIR = ROOT / "src" / "kaiwa_app"
LOADED_FONTS = [ROOT / "fonts" / "NotoSansJP-Regular.ttf"]
ALLOW_FILE = ROOT / "tools" / "check_lang_allow.txt"
BASELINE_FILE = ROOT / "tools" / "check_lang_bypass_baseline.txt"
DICT_MGMT = ROOT / "src" / "kaiwa_core" / "cpp" / "corpus" / "dict_mgmt.cc"
PUBLISHED_CORPUS = ROOT / "src" / "kaiwa_core" / "cpp" / "corpus" / "published_corpus.cc"

# Files that build interface text without drawing it themselves. Files that
# draw (ImGui, GDI text, native menus, message boxes) are found by looking.
TEXT_MODULES = {
    "familiarity.cc",
    "translation_source.cc",
    "speech.cc",
    "hotkeys.cc",
    "tour/tour_chapters.cc",
    "update_window.cc",
    "ui_text.cc",
    "word_card_model.cc",
    "flashcard_save.cc",
}
DRAWS = re.compile(r"\bImGui::|\bDrawTextW\b|\bInsertMenu\w*\(|\bMessageBox\w*\(|\bshowStatus\(|->AddText\(")

AREAS = ["common", "setup", "settings", "card", "dictionary", "anki", "grammar", "update", "welcome", "watch",
         "capture", "tray", "hotkeys", "tour", "hear"]
RULES = {"en": ["one", "other"], "ru": ["one", "few", "many"]}
CATEGORY_ORDER = ["one", "few", "many", "other"]

KEY_RE = re.compile(r"^[a-z0-9_]+(\.[a-z0-9_]+)+$")
PLACEHOLDER_RE = re.compile(r"\{([a-z_]+|key:[a-z0-9_.]+)\}")
JAPANESE_RE = re.compile(r"[\u3040-\u30ff\u3400-\u4dbf\u4e00-\u9fff\uff66-\uff9f]")

SOURCE_PREFIX = "# en:"
TERMS_BEGIN = "# == Terms =="
TERMS_END = "# == End terms =="


# ─────────────────────────────────────────────────────────────────────────
# The file format. A port of src/kaiwa_app/lang_table.cc: the self-test and
# tests/cpp/ui/tst_lang_table.cc share their cases, so the two cannot drift.
# ─────────────────────────────────────────────────────────────────────────

@dataclass
class Phrase:
    text: str | None = None
    forms: dict[str, str] = field(default_factory=dict)
    source: str = ""
    has_source: bool = False
    area: str = ""
    line: int = 0
    path: str = ""

    @property
    def plural(self) -> bool:
        return bool(self.forms)

    def values(self) -> list[str]:
        return list(self.forms.values()) if self.plural else [self.text or ""]


@dataclass
class Diagnostic:
    path: str
    line: int
    message: str


@dataclass
class Language:
    code: str
    name: str = ""
    rule: str = "en"
    has_rule: bool = False
    phrases: dict[str, Phrase] = field(default_factory=dict)
    reviewed: dict[str, str] = field(default_factory=dict)
    areas: set[str] = field(default_factory=set)
    never: list[str] = field(default_factory=list)
    diagnostics: list[Diagnostic] = field(default_factory=list)
    order: list[str] = field(default_factory=list)   # keys in file order, for --sync


def rel(path: Path) -> str:
    """A path as the messages show it: relative to the repository when inside it."""
    try:
        return path.resolve().relative_to(ROOT).as_posix()
    except ValueError:
        return path.as_posix()


def unescape(s: str) -> str:
    out = []
    i = 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s) and s[i + 1] in "n\\s":
            out.append({"n": "\n", "\\": "\\", "s": " "}[s[i + 1]])
            i += 2
            continue
        out.append(s[i])
        i += 1
    return "".join(out)


def escape(s: str) -> str:
    out = []
    for i, c in enumerate(s):
        if c == "\\":
            out.append("\\\\")
        elif c == "\n":
            out.append("\\n")
        elif c == " " and (i == 0 or i == len(s) - 1):
            out.append("\\s")
        else:
            out.append(c)
    return "".join(out)


def source_of(english: Phrase) -> str:
    if english.plural:
        return " | ".join(escape(english.forms[c]) for c in CATEGORY_ORDER if c in english.forms)
    return escape(english.text or "")


def parse_into(lang: Language, area: str, text: str, path: str = "") -> None:
    path = path or f"{lang.code}/{area}"

    def diag(line: int, message: str) -> None:
        lang.diagnostics.append(Diagnostic(path, line, message))

    text = text.rstrip("\0")
    if text.startswith("\ufeff"):
        text = text[1:]
    headers_file = area == "_language"
    if not headers_file:
        lang.areas.add(area)
    prefix = area + "."
    in_terms = False
    pending = None
    last_plural = None

    for line_no, raw in enumerate(text.split("\n"), start=1):
        line = raw[:-1] if raw.endswith("\r") else raw
        trimmed = line.strip(" \t")
        if not trimmed:
            continue
        if trimmed.startswith("#"):
            if trimmed.startswith(SOURCE_PREFIX):
                pending = trimmed[len(SOURCE_PREFIX):].strip(" \t")
            elif trimmed == TERMS_BEGIN:
                in_terms = True
            elif trimmed == TERMS_END:
                in_terms = False
            elif in_terms and headers_file:
                cells = trimmed[1:].split("|")
                if len(cells) >= 3:
                    never = cells[2].strip()
                    if never.lower() != "never":
                        lang.never += [t.strip().lower() for t in never.split(",") if t.strip()]
            continue
        if "=" not in trimmed:
            diag(line_no, "not a comment, a header or an entry (no '=')")
            continue
        name, _, value = trimmed.partition("=")
        name = name.strip(" \t")
        value = unescape(value.strip(" \t"))

        if name in ("language", "plural"):
            if not headers_file:
                diag(line_no, f"'{name}' belongs in _language.lang")
            elif name == "language":
                lang.name = value
            elif value in RULES:
                lang.rule = value
                lang.has_rule = True
            else:
                lang.rule = "en"
                diag(line_no, f"unknown plural rule '{value}'; English's is used")
            continue
        if name == "reviewed":
            if headers_file:
                diag(line_no, "'reviewed' belongs in an area file")
            elif not value:
                diag(line_no, "'reviewed =' needs who and when")
            else:
                lang.reviewed[area] = value
            continue
        if headers_file:
            diag(line_no, "phrases belong in an area file, not _language.lang")
            continue

        key, form = name, None
        if "[" in name:
            open_at = name.index("[")
            form = name[open_at + 1:-1] if name.endswith("]") else ""
            if form not in CATEGORY_ORDER:
                diag(line_no, f"'{name}': the form must be [one], [few], [many] or [other]")
                continue
            key = name[:open_at]
        if not KEY_RE.match(key):
            diag(line_no, f"'{key}' is not a key (lowercase segments joined by dots)")
            continue
        if not key.startswith(prefix):
            diag(line_no, f"'{key}' is outside its area: keys here begin with '{prefix}'")
            continue
        if form is not None and form not in RULES.get(lang.rule, RULES["en"]):
            diag(line_no, f"'{name}': this language's plural rule has no '{form}'")
            continue

        found = lang.phrases.get(key)
        continues = (form is not None and found is not None and found.plural and last_plural == key
                     and form not in found.forms)
        if found is not None and not continues:
            if (form is not None) != found.plural:
                diag(line_no, f"'{key}' is both a plain and a plural phrase")
            else:
                diag(line_no, f"'{key}' is defined twice; this line wins")
            del lang.phrases[key]
            found = None
        if found is None:
            found = Phrase(area=area, line=line_no, path=path, has_source=pending is not None,
                           source=pending or "")
            lang.phrases[key] = found
            if key not in lang.order:
                lang.order.append(key)
        pending = None
        if form is not None:
            found.forms[form] = value
            last_plural = key
        else:
            found.text = value
            last_plural = None


def placeholders_of(text: str) -> set[str]:
    return set(PLACEHOLDER_RE.findall(text))


def load_languages(lang_dir: Path = LANG_DIR) -> dict[str, Language]:
    languages: dict[str, Language] = {}
    if not lang_dir.is_dir():
        return languages
    for code_dir in sorted(p for p in lang_dir.iterdir() if p.is_dir()):
        lang = Language(code_dir.name)
        files = sorted(code_dir.glob("*.lang"), key=lambda p: p.stem)  # "_language" first
        for f in files:
            raw = f.read_bytes()
            try:
                text = raw.decode("utf-8")
            except UnicodeDecodeError as e:
                lang.diagnostics.append(Diagnostic(rel(f), 0,
                                                   f"not valid UTF-8 at byte {e.start}; the file was not loaded"))
                continue
            parse_into(lang, f.stem, text, rel(f))
        languages[lang.code] = lang
    return languages


# ─────────────────────────────────────────────────────────────────────────
# Release status (research R19). Mirrors Lang::status in lang_table.cc.
# ─────────────────────────────────────────────────────────────────────────

@dataclass
class Status:
    released: bool
    missing: list[str]
    stale: list[str]
    unreviewed: list[str]
    missing_areas: list[str]
    diagnostics: int

    def summary(self) -> str:
        if self.released:
            return "released"
        parts = []
        for n, one, many in ((len(self.missing), "missing", "missing"), (len(self.stale), "stale", "stale"),
                             (len(self.unreviewed), "area unreviewed", "areas unreviewed"),
                             (len(self.missing_areas), "area without a file", "areas without a file"),
                             (self.diagnostics, "file problem", "file problems")):
            if n:
                parts.append(f"{n} {one if n == 1 else many}")
        return "draft: " + ", ".join(parts)


def status(lang: Language, english: Language) -> Status:
    if lang.code == english.code:
        return Status(True, [], [], [], [], 0)
    missing_areas = sorted(a for a in english.areas if a not in lang.areas)
    unreviewed = sorted(a for a in english.areas if a in lang.areas and a not in lang.reviewed)
    needed = RULES.get(lang.rule, RULES["en"])
    missing, stale = [], []
    for key, en in english.phrases.items():
        tr = lang.phrases.get(key)
        if tr is None:
            missing.append(key)
            continue
        complete = tr.plural == en.plural and (not tr.plural or all(c in tr.forms for c in needed))
        if not complete:
            missing.append(key)
        elif not tr.has_source or tr.source != source_of(en):
            stale.append(key)
    released = not (missing or stale or unreviewed or missing_areas or lang.diagnostics)
    return Status(released, sorted(missing), sorted(stale), unreviewed, missing_areas, len(lang.diagnostics))


# ─────────────────────────────────────────────────────────────────────────
# Source scanning: comments and log calls blanked, string literals found.
# ─────────────────────────────────────────────────────────────────────────

STRING_RE = re.compile(r'(?:\bu8|\bL)?"((?:[^"\\\n]|\\.)*)"')


def blank_comments(src: str) -> str:
    """Comments become spaces (newlines kept), strings untouched."""
    out = list(src)
    i, n = 0, len(src)
    while i < n:
        c = src[i]
        if c == '"' or c == "'":
            quote = c
            i += 1
            while i < n and src[i] != quote and src[i] != "\n":
                i += 2 if src[i] == "\\" else 1
            i += 1
        elif src.startswith("//", i):
            while i < n and src[i] != "\n":
                out[i] = " "
                i += 1
        elif src.startswith("/*", i):
            while i < n and not src.startswith("*/", i):
                if src[i] != "\n":
                    out[i] = " "
                i += 1
            for k in range(i, min(i + 2, n)):
                out[k] = " "
            i += 2
        else:
            i += 1
    return "".join(out)


def call_span(src: str, open_paren: int) -> int:
    """Index just past the parenthesis that closes the one at open_paren."""
    depth, i, n = 0, open_paren, len(src)
    while i < n:
        c = src[i]
        if c == '"' or c == "'":
            quote = c
            i += 1
            while i < n and src[i] != quote and src[i] != "\n":
                i += 2 if src[i] == "\\" else 1
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return n


LOG_CALL_RE = re.compile(r"\b(?:LOG_[A-Z]+|Log::get\(\)\.log|RECORD_CALL|IM_CHECK\w*|ctx->Log\w*)\s*\(")


def blank_logs(src: str) -> str:
    """Log calls keep English (research R16); their text is not interface text."""
    out = list(src)
    for m in LOG_CALL_RE.finditer(src):
        end = call_span(src, m.end() - 1)
        for k in range(m.start(), end):
            if out[k] != "\n":
                out[k] = " "
    return "".join(out)


def prepared(src: str) -> str:
    return blank_logs(blank_comments(src))


def line_of(src: str, index: int) -> int:
    return src.count("\n", 0, index) + 1


SPECIFIER_RE = re.compile(r"%[-+ #0]*(?:\*|\d+)?(?:\.(?:\*|\d+))?(?:hh|h|ll|l|z|j|t|L)?[diouxXeEfgGcspn%]")
ESCAPE_RE = re.compile(r"\\(?:x[0-9A-Fa-f]+|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8}|[0-7]{1,3}|.)")


def visible(literal: str) -> str:
    """What a literal would show: escapes, printf specifiers and hidden IDs removed."""
    s = literal.split("##", 1)[0]
    s = ESCAPE_RE.sub(" ", s)
    s = SPECIFIER_RE.sub(" ", s)
    return s


def has_letters(literal: str) -> bool:
    return re.search(r"[A-Za-z]", visible(literal)) is not None


# Punctuation counts only where a sentence has it: before a space or at the
# end. "ui.language" and "deck.name" are keys, "Ready." is a sentence.
WORDS_RE = re.compile(r"[A-Za-z]{2,}(?:[.,:;!?\u2026]+(?=\s|$)|\s)|\s[A-Za-z]{2,}")


def has_words(literal: str) -> bool:
    """Words, as a sentence has them: letters beside a space or punctuation.
    Paths ("/models/ppocr"), file names ("x.exe") and IDs do not qualify."""
    return WORDS_RE.search(visible(literal)) is not None


INTERFACE_CALL_RE = re.compile(
    r"(?:\bImGui::(?:Text|TextUnformatted|TextWrapped|TextDisabled|TextColored|BulletText|LabelText|SeparatorText|"
    r"Button|SmallButton|Checkbox|RadioButton|Selectable|MenuItem|BeginMenu|BeginTabItem|CollapsingHeader|"
    r"TreeNode|TreeNodeEx|Combo|BeginCombo|SliderInt|SliderFloat|InputText|InputInt|SetTooltip|OpenPopup|"
    r"BeginPopupModal|Begin|TableSetupColumn|SetItemTooltip|ProgressBar|CalcTextSize|TextLink|TextLinkOpenURL)"
    r"|\bkaiwa\w*(?:Button|StatusText|LabelValue|SectionHeader|Hint)"
    r"|(?:->|\.)AddText|\bDrawTextW|\bInsertMenu\w*|\bAppendMenu\w*|\bMessageBox\w*|\bshowStatus|"
    r"\bshowTrayBalloon|\bsetTrayTooltip|\bSetWindowText\w*)\s*\(")

# Any namespace prefix: KaiwaUI::Text::tr, the ui::tr alias the screens use, or none.
LOOKUP = r"(?:\w+::)*(?:tr|fill|plural)\("
FORMAT_FIRST_RE = re.compile(r"\bImGui::(?:Text|TextWrapped|TextDisabled|BulletText|SetTooltip)\(\s*" + LOOKUP)
FORMAT_SECOND_RE = re.compile(r"\bImGui::(?:TextColored|LabelText)\(\s*[^,()]*(?:\([^()]*\))?[^,()]*,\s*" + LOOKUP)
FORMATTING_CALL_RE = re.compile(r"\b(?:std::format|s?n?printf|swprintf|std::vformat)\s*\(")
KEY_USE_RE = re.compile(r"(?<![\w.:])(?:\w+::)*(tr|label|fill|plural|has|key)\(\s*\"([^\"]+)\"")
# ui::term("grammar.term.", english): a key prefix; the keys under it are used.
TERM_PREFIX_RE = re.compile(r"(?<![\w.:])(?:\w+::)*(?:term|keyFor)\(\s*\"([a-z0-9_.]+\.)\"")
KEY_PREFIX_USE_RE = re.compile(r"(?<![\w.:])(?:\w+::)*(?:tr|label|fill|plural)\(\s*\"([a-z0-9_.]+\.)\"\s*\+")


@dataclass
class Finding:
    check: str
    where: str
    message: str
    literal: str = ""   # for bypass / formatting: the baseline identity
    file: str = ""


LOOKUP_CALL_RE = re.compile(r"(?<![\w.:])(?:\w+::)*(?:tr|label|fill|plural|has|term|key|keyFor)\(")


def blank_lookup_literals(text: str) -> str:
    """Literals inside a lookup call are keys, window IDs and placeholder
    names, not text shown as written."""
    out = list(text)
    for m in LOOKUP_CALL_RE.finditer(text):
        end = call_span(text, m.end() - 1)
        for lit in STRING_RE.finditer(text, m.end(), end):
            for k in range(lit.start(), lit.end()):
                out[k] = " "
    return "".join(out)


def scan_source(name: str, src: str) -> list[Finding]:
    """bypass (6), format (7) and formatting (10) findings in one source."""
    findings: list[Finding] = []
    text = blank_lookup_literals(prepared(src))
    reported: set[int] = set()   # literal positions already named, so each is reported once

    def report(check: str, lit: re.Match, message: str) -> None:
        reported.add(lit.start())
        findings.append(Finding(check, f"src/kaiwa_app/{name}:{line_of(text, lit.start())}",
                                message.format(lit=lit.group(1)), lit.group(1), name))

    # 10 formatting: text built by std::format / printf, or by '+'.
    for m in FORMATTING_CALL_RE.finditer(text):
        end = call_span(text, m.end() - 1)
        for lit in STRING_RE.finditer(text, m.end(), end):
            if has_words(lit.group(1)):
                report("formatting", lit, "\"{lit}\" is text built by formatting")
                break
    for lit in STRING_RE.finditer(text):
        before = text[:lit.start()].rstrip()
        after = text[lit.end():].lstrip()
        joined = before.endswith("+") or before.endswith("+=") or after.startswith("+")
        if joined and has_words(lit.group(1)) and lit.start() not in reported:
            report("formatting", lit, "\"{lit}\" is text built by concatenation")

    # 6 bypass: any letters at all inside an interface call...
    for m in INTERFACE_CALL_RE.finditer(text):
        end = call_span(text, m.end() - 1)
        for lit in STRING_RE.finditer(text, m.end(), end):
            if has_letters(lit.group(1)) and lit.start() not in reported:
                report("bypass", lit, "\"{lit}\" goes to the screen without the lookup")
    # ...and any sentence anywhere else in a file that draws or builds
    # interface text: assigned to a message, returned, or held as data, it
    # reaches the screen all the same.
    for lit in STRING_RE.finditer(text):
        if has_words(lit.group(1)) and lit.start() not in reported:
            report("bypass", lit, "\"{lit}\" is interface text outside the lookup")

    # 7 format: a looked-up phrase read as a printf format.
    for regex in (FORMAT_FIRST_RE, FORMAT_SECOND_RE):
        for m in regex.finditer(text):
            findings.append(Finding("format", f"src/kaiwa_app/{name}:{line_of(text, m.start())}",
                                    "a looked-up phrase is used as a printf format; pass it as (\"%s\", text)"))
    return findings


def interface_sources(src_dir: Path = SRC_DIR) -> dict[str, str]:
    """The app's sources that make interface text, by name under src_dir.
    tour/ too (spec 031): the tour's screen is interface like any other."""
    out = {}
    for f in sorted(src_dir.glob("*.cc")) + sorted(src_dir.glob("tour/*.cc")):
        src = f.read_text(encoding="utf-8", errors="replace")
        name = f.relative_to(src_dir).as_posix()
        if name in TEXT_MODULES or DRAWS.search(prepared(src)):
            out[name] = src
    return out


def used_keys(sources: dict[str, str]) -> tuple[list[tuple[str, str, int]], set[str]]:
    uses, prefixes = [], set()
    for name, src in sources.items():
        text = prepared(src)
        for m in KEY_USE_RE.finditer(text):
            key = m.group(2)
            if KEY_RE.match(key):
                uses.append((key, name, line_of(text, m.start())))
        for m in KEY_PREFIX_USE_RE.finditer(text):
            prefixes.add(m.group(1))
        for m in TERM_PREFIX_RE.finditer(text):
            prefixes.add(m.group(1))
        if name == "tour/tour_chapters.cc":
            for lit in STRING_RE.finditer(text):
                if re.match(r"^tour\.[a-z0-9_.]+$", lit.group(1)):
                    uses.append((lit.group(1), name, line_of(text, lit.start())))
    return uses, prefixes


def core_token_keys() -> list[tuple[str, str]]:
    """The phrases the core's progress tokens need (research R17 F11), each
    with where the token comes from. A screen shows update.progress.<token>
    for the dictionary update and update.corpus.<stage> for the corpus
    download; a token with no phrase would reach the screen as its key."""
    keys = []
    if DICT_MGMT.exists():
        text = DICT_MGMT.read_text(encoding="utf-8", errors="replace")
        table = re.search(r"kProgressTexts\[\]\s*=\s*\{(.*?)\};", text, re.DOTALL)
        for m in re.finditer(r'\{\s*"([a-z_.]+)"\s*,\s*"[^"]*"\s*\}', table.group(1) if table else ""):
            keys.append((f"update.progress.{m.group(1)}", "src/kaiwa_core/cpp/corpus/dict_mgmt.cc"))
    if PUBLISHED_CORPUS.exists():
        text = PUBLISHED_CORPUS.read_text(encoding="utf-8", errors="replace")
        for stage in sorted(set(re.findall(r'(?:\bsay|\(\*s->progress\))\(\s*"([a-z_]+)"\s*,', text))):
            keys.append((f"update.corpus.{stage}", "src/kaiwa_core/cpp/corpus/published_corpus.cc"))
    return keys


# ─────────────────────────────────────────────────────────────────────────
# The allow-list and the baseline.
# ─────────────────────────────────────────────────────────────────────────

def read_pairs(path: Path) -> set[tuple[str, ...]]:
    pairs = set()
    if not path.exists():
        return pairs
    for raw in path.read_text(encoding="utf-8").splitlines():
        if not raw.strip() or raw.lstrip().startswith("#"):
            continue
        cells = raw.split("\t")
        if len(cells) > 1 and cells[-1].startswith("# "):
            cells = cells[:-1]   # the reason; a literal may itself begin with '#'
        pairs.add(tuple(c.strip() if i == 0 else c for i, c in enumerate(cells) if c != ""))
    return pairs


# ─────────────────────────────────────────────────────────────────────────
# The checks.
# ─────────────────────────────────────────────────────────────────────────

def load_font_cmaps() -> list[set[int]]:
    try:
        from fontTools.ttLib import TTFont  # noqa: PLC0415 - optional until this check runs
    except ImportError:
        print("check_lang: cannot run: fontTools is not installed (python -m pip install fonttools)", file=sys.stderr)
        sys.exit(2)
    cmaps = []
    for font in LOADED_FONTS:
        if not font.exists():
            print(f"check_lang: cannot run: the font {rel(font)} is not there", file=sys.stderr)
            sys.exit(2)
        cmaps.append(set(TTFont(str(font)).getBestCmap().keys()))
    return cmaps


# A tour caption is the bare fact of what to do (spec 031 FR-019): at most
# this many words in English [H], a placeholder counting as one.
CAPTION_WORDS = 12
CAPTION_KEY_RE = re.compile(r"^tour\.[a-z0-9_.]+\.caption$")


def check_languages(languages: dict[str, Language], cmaps: list[set[int]], allow: set[tuple[str, ...]]) \
        -> list[Finding]:
    findings: list[Finding] = []
    english = languages["en"]
    for key, ph in english.phrases.items():
        if CAPTION_KEY_RE.match(key):
            words = len(PLACEHOLDER_RE.sub("X", ph.text).split())
            if words > CAPTION_WORDS:
                findings.append(Finding("caption-length", f"{ph.path}:{ph.line}",
                                        f"{key} is {words} words; a tour caption is at most {CAPTION_WORDS}"))
    for lang in languages.values():
        for d in lang.diagnostics:
            findings.append(Finding("parse", f"{d.path}:{d.line}", d.message))
        for key, ph in lang.phrases.items():
            where = f"{ph.path}:{ph.line}"
            for value in ph.values():
                for ch in sorted(set(value) - {"\n"}):
                    if cmaps and not any(ord(ch) in cm for cm in cmaps):
                        findings.append(Finding("characters", where, f"{key} U+{ord(ch):04X} ({ch}) is in no loaded font"))
                if JAPANESE_RE.search(value) and (key,) not in allow and (key, "japanese") not in allow:
                    findings.append(Finding("no-japanese", where, f"{key} contains Japanese, which is content and "
                                                                   "is never looked up (FR-021)"))
                # Placeholders are names the code fills, not words anyone reads.
                readable = PLACEHOLDER_RE.sub(" ", value)
                for term in lang.never:
                    if re.search(rf"(?<!\w){re.escape(term)}(?!\w)", readable, re.IGNORECASE) and (key, term) not in allow:
                        findings.append(Finding("terms", where, f"{key} uses '{term}', which {lang.code}'s terms "
                                                                "table rules out"))
            if lang is english:
                continue
            en = english.phrases.get(key)
            if en is None:
                findings.append(Finding("orphans", where, f"{key} has no English phrase any more"))
                continue
            if en.plural != ph.plural:
                findings.append(Finding("plurals", where, f"{key} is {'plural' if ph.plural else 'plain'} here and "
                                                          f"{'plural' if en.plural else 'plain'} in English"))
                continue
            en_names = set().union(*(placeholders_of(v) for v in en.values()))
            tr_names = set().union(*(placeholders_of(v) for v in ph.values()))
            if ph.plural:
                en_names.discard("count")
                tr_names.discard("count")
            if en_names != tr_names:
                missing = ", ".join(sorted(en_names - tr_names)) or "-"
                extra = ", ".join(sorted(tr_names - en_names)) or "-"
                findings.append(Finding("placeholders", where, f"{key}: missing {{{missing}}}, extra {{{extra}}}"))
    return findings


def check_sources(languages: dict[str, Language], sources: dict[str, str]) -> tuple[list[Finding], list[str]]:
    english = languages["en"]
    findings: list[Finding] = []
    uses, prefixes = used_keys(sources)
    for key, name, line in uses:
        if key not in english.phrases:
            findings.append(Finding("keys-exist", f"src/kaiwa_app/{name}:{line}", f"{key} (no English phrase)"))
    token_keys = core_token_keys()
    for key, where in token_keys:
        if key not in english.phrases:
            findings.append(Finding("keys-exist", where, f"{key} (the core reports '{key.rsplit('.', 1)[1]}')"))
    for name, src in sources.items():
        findings += scan_source(name, src)
    used = {k for k, _, _ in uses} | {k for k, _ in token_keys}
    unused = sorted(k for k in english.phrases
                    if k not in used and not any(k.startswith(p) for p in prefixes))
    return findings, unused


def apply_allow_and_baseline(findings: list[Finding], allow: set[tuple[str, ...]],
                             baseline: set[tuple[str, ...]] | None) -> tuple[list[Finding], int]:
    kept, known = [], 0
    seen = set()
    for f in findings:
        if f.check in ("bypass", "formatting"):
            if (f.file, f.literal) in allow:
                continue
            identity = (f.check, f.file, f.literal)
            if baseline is not None and identity in baseline:
                known += 1
                seen.add(identity)
                continue
        kept.append(f)
    if baseline is not None:
        for entry in sorted(baseline - seen):
            if len(entry) == 3:
                kept.append(Finding(entry[0], f"tools/{BASELINE_FILE.name}",
                                    f"\"{entry[2]}\" in {entry[1]} is no longer there: delete its baseline line"))
    return kept, known


# ─────────────────────────────────────────────────────────────────────────
# --sync and --review: the translator's and the reviewer's view.
# ─────────────────────────────────────────────────────────────────────────

def sync(code: str, languages: dict[str, Language], lang_dir: Path = LANG_DIR) -> list[Path]:
    english = languages["en"]
    target = lang_dir / code
    if not (target / "_language.lang").exists():
        print(f"check_lang: cannot sync: create {rel(target)}"
              "/_language.lang first (language =, plural =, the terms table)", file=sys.stderr)
        sys.exit(2)
    lang = languages.get(code) or Language(code)
    rule = RULES.get(lang.rule, RULES["en"])
    written = []
    for area in sorted(english.areas):
        path = target / f"{area}.lang"
        existing = path.read_text(encoding="utf-8") if path.exists() else (
            f"# {area}: translated from lang/en/{area}.lang. Each phrase sits under the English it translates.\n"
            f"# Uncomment a line to translate it; add 'reviewed = <name>, <date>' once a fluent speaker has\n"
            f"# read the whole file (specs/024-ui-localization/contracts/lang-file.md).\n")
        stubbed = set(re.findall(r"^#\s*([a-z0-9_.]+)(?:\[[a-z]+\])?\s*=", existing, re.MULTILINE))
        additions = []
        for key in english.order:
            en = english.phrases[key]
            if en.area != area or key in lang.phrases or key in stubbed:
                continue
            additions.append(f"# en: {source_of(en)}")
            if en.plural:
                additions += [f"# {key}[{c}] = " for c in rule]
            else:
                additions.append(f"# {key} = ")
        if additions or not path.exists():
            text = existing if existing.endswith("\n") else existing + "\n"
            text += ("\n" if additions and existing.strip() else "") + "\n".join(additions) + ("\n" if additions else "")
            path.write_text(text, encoding="utf-8", newline="\n")
            written.append(path)
    return written


def review(code: str, languages: dict[str, Language]) -> None:
    english, lang = languages["en"], languages[code]
    st = status(lang, english)
    print(f"{code} ({lang.name}): {st.summary()}")
    for area in sorted(english.areas):
        mark = lang.reviewed.get(area)
        stale = [k for k in st.stale if english.phrases[k].area == area]
        missing = [k for k in st.missing if english.phrases[k].area == area]
        state = f"reviewed by {mark}" if mark else ("no file" if area in st.missing_areas else "NOT reviewed")
        print(f"\n  {area}.lang: {state}; {len(missing)} missing, {len(stale)} stale")
        for key in stale:
            tr = lang.phrases[key]
            print(f"    stale {key}  (line {tr.line})")
            print(f"      was: {tr.source if tr.has_source else '(no # en: line)'}")
            print(f"      now: {source_of(english.phrases[key])}")
            print(f"      once the translation matches the new English, set its line to:  # en: "
                  f"{source_of(english.phrases[key])}")
        for key in missing:
            print(f"    missing {key}")


# ─────────────────────────────────────────────────────────────────────────
# Self-test: every check against cases with a known verdict.
# ─────────────────────────────────────────────────────────────────────────

def self_test() -> int:
    failures = []

    def expect(name: str, ok: bool) -> None:
        if not ok:
            failures.append(name)

    def one(area: str, text: str, code: str = "en") -> Language:
        lang = Language(code)
        parse_into(lang, area, text)
        return lang

    # contracts/lang-file.md, shared with tst_lang_table.cc
    expect("plain", one("a", "a.b = Hello   \n").phrases["a.b"].text == "Hello")
    expect("outside area", len(one("a", "x.b = Hello\n").diagnostics) == 1)
    expect("\\s", one("a", "a.b = \\sHello\n").phrases["a.b"].text == " Hello")
    expect("\\n", one("a", "a.b = one\\ntwo\n").phrases["a.b"].text == "one\ntwo")
    expect("other backslash", one("a", "a.b = keep\\q\n").phrases["a.b"].text == "keep\\q")
    expect("percent", placeholders_of(one("a", "a.b = 50% of {count}\n").phrases["a.b"].text) == {"count"})
    expect("not placeholders", placeholders_of("{nope {Big}") == set())
    en_rule = Language("en")
    parse_into(en_rule, "_language", "language = English\nplural = en\n")
    parse_into(en_rule, "a", "a.b[few] = x\n")
    expect("form not in rule", len(en_rule.diagnostics) == 1)
    expect("malformed key", bool(one("a", "A.b = x\n").diagnostics) and bool(one("ab", "ab = x\n").diagnostics))
    dup = Language("en")
    parse_into(dup, "a", "a.b = first\n")
    parse_into(dup, "a", "a.b = second\n")
    expect("duplicate", dup.phrases["a.b"].text == "second" and len(dup.diagnostics) == 1)
    expect("plain and plural", bool(one("a", "a.b = x\na.b[one] = y\n").diagnostics))
    expect("hash in value", one("a", "a.b = x # not a comment\n").phrases["a.b"].text == "x # not a comment")
    bom = one("_language", "\ufefflanguage = X\r\nplural = en\r\n\0")
    expect("bom crlf nul", bom.name == "X" and bom.has_rule and not bom.diagnostics)
    expect("reviewed", one("a", "reviewed = T, 2026-09-23\n").reviewed.get("a") == "T, 2026-09-23")
    expect("reviewed empty", bool(one("a", "reviewed = \n").diagnostics))
    src = one("a", "# en: Hello\na.b = Privet\n")
    expect("source line", src.phrases["a.b"].has_source and src.phrases["a.b"].source == "Hello")

    # caption length (spec 031 FR-019)
    captions = Language("en")
    parse_into(captions, "tour", "tour.a.caption = one two three four five six seven eight nine ten {key:x.y} twelve\n"
                                 "tour.b.caption = one two three four five six seven eight nine ten eleven twelve 13\n"
                                 "tour.c.title = one two three four five six seven eight nine ten eleven twelve 13\n")
    long_ones = [f.message for f in check_languages({"en": captions}, [], set()) if f.check == "caption-length"]
    expect("caption length", len(long_ones) == 1 and long_ones[0].startswith("tour.b.caption"))

    # status
    en = Language("en")
    parse_into(en, "_language", "language = English\nplural = en\n")
    parse_into(en, "a", "a.hello = Hello\na.count[one] = {count} thing\na.count[other] = {count} things\n")

    def ru(extra: str = "", reviewed: bool = True) -> Language:
        lang = Language("ru")
        parse_into(lang, "_language", "language = R\nplural = ru\n")
        parse_into(lang, "a", ("reviewed = T, 2026-09-23\n" if reviewed else "") +
                   "# en: Hello\na.hello = P\n# en: {count} thing | {count} things\n"
                   "a.count[one] = {count} a\na.count[few] = {count} b\na.count[many] = {count} c\n" + extra)
        return lang

    expect("released", status(ru(), en).released)
    expect("unreviewed", status(ru(reviewed=False), en).unreviewed == ["a"])
    en2 = Language("en")
    parse_into(en2, "_language", "language = English\nplural = en\n")
    parse_into(en2, "a", "a.hello = Hello!\na.count[one] = {count} thing\na.count[other] = {count} things\n")
    expect("stale", status(ru(), en2).stale == ["a.hello"])
    en3 = Language("en")
    parse_into(en3, "_language", "language = English\nplural = en\n")
    parse_into(en3, "a", "a.hello = Hello\na.count[one] = {count} thing\na.count[other] = {count} things\na.new = N\n")
    expect("missing", status(ru(), en3).missing == ["a.new"])
    parse_into(en3, "b", "b.x = X\n")
    expect("missing area", status(ru(), en3).missing_areas == ["b"])

    # language checks
    langs = {"en": en, "ru": ru("a.extra = orphan\n")}
    kinds = {f.check for f in check_languages(langs, [], set())}
    expect("orphans", "orphans" in kinds)
    bad = ru()
    bad.phrases["a.hello"].text = "P {name}"
    expect("placeholders", "placeholders" in {f.check for f in check_languages({"en": en, "ru": bad}, [], set())})
    plainplural = ru()
    plainplural.phrases["a.count"] = Phrase(text="x", has_source=True, source="{count} thing | {count} things",
                                            area="a")
    expect("plurals", "plurals" in {f.check for f in check_languages({"en": en, "ru": plainplural}, [], set())})
    expect("characters", "characters" in {f.check for f in check_languages({"en": one("a", "a.b = \u0404\n")},
                                                                            [set(range(0, 0x400))], set())})
    expect("characters ok", not check_languages({"en": one("a", "a.b = ok\n")}, [set(range(0, 0x400))], set()))
    termed = one("a", "a.b = The OCR is ready\n")
    termed.never = ["ocr"]
    expect("terms", "terms" in {f.check for f in check_languages({"en": termed}, [], set())})
    termed2 = one("a", "a.b = Bocra\n")
    termed2.never = ["ocr"]
    expect("terms whole word", not check_languages({"en": termed2}, [], set()))
    termed3 = one("a", "a.b = Step {index} of {count}\n")
    termed3.never = ["index"]
    expect("terms skip placeholders", not check_languages({"en": termed3}, [], set()))
    expect("no-japanese", "no-japanese" in {f.check for f in check_languages({"en": one("a", "a.b = \u3042\n")},
                                                                              [], set())})

    # source checks
    def kinds_in(code: str) -> list[str]:
        return [f.check for f in scan_source("x.cc", code)]

    expect("bypass Button", kinds_in('ImGui::Button("Save");') == ["bypass"])
    expect("bypass format words", kinds_in('ImGui::Text("%d%s lookup", n, s);') == ["bypass"])
    expect("bypass hidden id after text", kinds_in('ImGui::Button("Download##x");') == ["bypass"])
    expect("not bypass: %s", kinds_in('ImGui::Text("%s: %d", a, b);') == [])
    expect("not bypass: hidden id", kinds_in('ImGui::BeginChild("##card_tabs");ImGui::Button("##x");') == [])
    expect("not bypass: escapes", kinds_in('ImGui::TextUnformatted("\\xE6\\x97\\xA5");') == [])
    expect("not bypass: lookup", kinds_in('ImGui::Button(label("settings.save"));') == [])
    expect("not bypass: ui alias", kinds_in('ImGui::Button(ui::label("settings.save", "Win"));') == [])
    expect("not bypass: term prefix", kinds_in('x = ui::term("grammar.term.", r.pos);') == [])
    expect("not bypass: stored key", kinds_in('s.statusKey = ui::key("grammar.status.ready");') == [])
    expect("format through alias", kinds_in('ImGui::TextWrapped(ui::tr("a.b"));') == ["format"])
    expect("not bypass: log", kinds_in('LOG_INFO("Saved {}\\n", x);') == [])
    expect("not bypass: comment", kinds_in('// ImGui::Button("Save");\n') == [])
    expect("bypass AddText", kinds_in('draw->AddText(font, s, p, c, "no words recognised");') == ["bypass"])
    expect("bypass wide", kinds_in('showStatus(L"No text recognized", true, 2.5);') == ["bypass"])
    expect("format", kinds_in('ImGui::Text(tr("a.b"));') == ["format"])
    expect("format second", kinds_in('ImGui::TextColored(col, fill("a.b", {}).c_str());') == ["format"])
    expect("not format", kinds_in('ImGui::Text("%s", tr("a.b"));') == [])
    expect("formatting concat", kinds_in('s = "No results found for \'" + q + "\'.";') == ["formatting"])
    expect("formatting format", kinds_in('e = std::format("Could not start the installer (error {}).", c);')
           == ["formatting"])
    expect("not formatting: path", kinds_in('p = dir + "/models/ppocr";') == [])
    expect("not formatting: id", kinds_in('l = s + "##Result" + i;') == [])
    expect("not formatting: file", kinds_in('d = "KaiwaLensInstaller-" + v + ".exe";') == [])
    expect("bypass assigned", kinds_in('s.message = "Dictionary update failed.";') == ["bypass"])
    expect("bypass returned", kinds_in('return "No Japanese voice is installed on this PC.";') == ["bypass"])
    expect("not bypass: settings key", kinds_in('x = settings.getString("ui.language", "");') == [])
    expect("not bypass: token", kinds_in('s.stage = "checking";') == [])
    expect("bypass: one-word sentence", kinds_in('s.message = "Ready.";') == ["bypass"])
    expect("bypass: ellipsis", kinds_in('s.message = "Analyzing...";') == ["bypass"])
    expect("bypass: column header", kinds_in('ImGui::TableSetupColumn("Form", 0, 0.4f);') == ["bypass"])
    expect("bypass: measured label", kinds_in('ImVec2 s = ImGui::CalcTextSize("Analyze");') == ["bypass"])
    expect("not bypass: dotted key", kinds_in('report("card.pitch.diagram");') == [])
    expect("one finding per literal", kinds_in('ImGui::Text("Save the file");') == ["bypass"])

    # --sync on a temporary tree
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        (base / "en").mkdir()
        (base / "ru").mkdir()
        (base / "en" / "_language.lang").write_text("language = English\nplural = en\n", encoding="utf-8")
        (base / "en" / "a.lang").write_text("a.hello = Hello\na.count[one] = {count} thing\n"
                                            "a.count[other] = {count} things\n", encoding="utf-8")
        (base / "ru" / "_language.lang").write_text("language = R\nplural = ru\n", encoding="utf-8")
        (base / "ru" / "a.lang").write_text("# en: Hello\na.hello = P\n", encoding="utf-8")
        before = (base / "ru" / "a.lang").read_text(encoding="utf-8")
        langs = load_languages(base)
        sync("ru", langs, base)
        after = (base / "ru" / "a.lang").read_text(encoding="utf-8")
        expect("sync keeps translations", after.startswith(before))
        expect("sync adds stubs", "# en: {count} thing | {count} things" in after
               and "# a.count[few] = " in after and "a.hello" not in after[len(before):])
        sync("ru", load_languages(base), base)
        expect("sync is idempotent", (base / "ru" / "a.lang").read_text(encoding="utf-8") == after)
        reloaded = load_languages(base)
        expect("stubs stay missing", status(reloaded["ru"], reloaded["en"]).missing == ["a.count"])

    for name in failures:
        print(f"check_lang: self-test FAILED: {name}")
    print(f"check_lang: self-test {'OK' if not failures else 'FAILED'} "
          f"({len(failures)} of the cases gave the wrong verdict)")
    return 1 if failures else 0


# ─────────────────────────────────────────────────────────────────────────

def main() -> int:
    # Findings and --review quote translations. Written to a pipe on
    # Windows, Python uses the ANSI code page, and the first Cyrillic
    # letter raised UnicodeEncodeError: the report was lost, not printed.
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")

    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--report", action="store_true")
    parser.add_argument("--review", metavar="CODE")
    parser.add_argument("--sync", metavar="CODE")
    parser.add_argument("--status", action="store_true")
    parser.add_argument("--require-complete", metavar="CODE", action="append", default=[])
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--write-baseline", action="store_true")
    args = parser.parse_args()

    if args.self_test:
        return self_test()

    languages = load_languages()
    if "en" not in languages:
        print(f"check_lang: cannot run: no English files under {rel(LANG_DIR)}/en", file=sys.stderr)
        return 2
    for code in [args.review, args.sync, *args.require_complete]:
        if code and code not in languages:
            print(f"check_lang: cannot run: no language '{code}' under {rel(LANG_DIR)}", file=sys.stderr)
            return 2

    if args.sync:
        for path in sync(args.sync, languages):
            print(f"check_lang: synced {rel(path)}")
        return 0
    english = languages["en"]
    statuses = {code: status(lang, english) for code, lang in languages.items()}
    if args.review:
        review(args.review, languages)
        return 0
    if args.status:
        for code, st in statuses.items():
            print(f"{code}: {st.summary()}")
        return 0

    allow = read_pairs(ALLOW_FILE)
    sources = interface_sources()
    findings = check_languages(languages, load_font_cmaps(), allow)
    source_findings, unused = check_sources(languages, sources)
    findings += source_findings

    if args.write_baseline:
        entries = sorted({(f.check, f.file, f.literal) for f in findings
                          if f.check in ("bypass", "formatting") and (f.file, f.literal) not in allow})
        BASELINE_FILE.write_text(
            "# Interface text not yet converted to the lookup (spec 024, US1). Each conversion deletes its\n"
            "# lines; check_lang.py fails on a new entry AND on an entry that is no longer found, so this\n"
            "# list only shrinks. US1 ends by deleting the file. Format: check<TAB>file<TAB>literal\n" +
            "".join(f"{c}\t{f}\t{lit}\n" for c, f, lit in entries), encoding="utf-8", newline="\n")
        print(f"check_lang: wrote {len(entries)} baseline entries to tools/{BASELINE_FILE.name}")
        return 0

    baseline = read_pairs(BASELINE_FILE) if BASELINE_FILE.exists() else None
    failures, known = apply_allow_and_baseline(findings, allow, baseline)
    for code in args.require_complete:
        if not statuses[code].released:
            failures.append(Finding("complete", code, f"required complete, but {statuses[code].summary()}"))

    for f in failures:
        print(f"check_lang: FAIL {f.check} {f.where} {f.message}")
    for key in unused:
        print(f"check_lang: warn unused {key}")
    if args.report:
        for code, st in statuses.items():
            for key in st.missing:
                print(f"check_lang: {code} missing {key}")
            for key in st.stale:
                print(f"check_lang: {code} stale {key}")
    if baseline is not None:
        print(f"check_lang: {known} known bypasses still to convert (tools/{BASELINE_FILE.name})")
    print("check_lang: status " + " · ".join(f"{code} {st.summary()}" for code, st in statuses.items()))
    print("check_lang: " + (f"{len(failures)} failure(s)" if failures else "OK (11 checks)"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
