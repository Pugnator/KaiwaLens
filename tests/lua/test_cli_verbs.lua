-- ============================================================================
-- test_cli_verbs.lua - kaiwa_cli's verbs, through the built program (spec 038,
-- contracts/cli.md, contracts/answers.md, docs/ENGINE-CLI.md).
--
-- Each verb is run as a person or another program runs it, `kaiwa_cli <verb>
-- --json <text>`, and its one line is read back and checked against what the
-- engine gives for known words. Every answer read is recorded to
-- tests/data/cli/<verb>.json, which tools/check_engine_cli.py --schema holds
-- to the document: an answer field the document does not name fails there.
--
-- Needs the dictionaries; skips without them. KAIWA_CLI names the program
-- (default build/bin/kaiwa_cli.exe, or build/bin/kaiwa_cli elsewhere).
--
-- Run from the repository root: kaiwa_cli --script tests/lua/test_cli_verbs.lua
-- ============================================================================
local lu = require('LuaUnit')

local VERBS = {"split", "analyze", "lemma", "explain", "grammar", "conjugate", "lookup", "examples"}

local function windows()
    return package.config:sub(1, 1) == "\\"
end

local function program()
    local named = os.getenv("KAIWA_CLI")
    if named and named ~= "" then
        return named
    end
    return windows() and "build\\bin\\kaiwa_cli.exe" or "build/bin/kaiwa_cli"
end

--- A file of this run's own in the temporary folder.
local function scratch(name)
    local dir = os.getenv("TEMP") or os.getenv("TMPDIR") or "/tmp"
    return dir .. (windows() and "\\" or "/") .. "kaiwa_cli_verbs_" .. name
end

local function ready()
    local ok, ids = pcall(function()
        return JmdictSearch.IDbyKanji("食べる")
    end)
    if not (ok and type(ids) == "table" and #ids > 0) then
        print("SKIP: the dictionaries are not available")
        return false
    end
    local probe = io.open(program(), "rb")
    if not probe then
        print("SKIP: " .. program() .. " is not there; set KAIWA_CLI")
        return false
    end
    probe:close()
    return true
end

-- ── A JSON reader for one answer ────────────────────────────────────────
-- Objects, arrays, strings with their escapes, numbers, true, false and
-- null: what an answer holds. Not a general parser.
local Json = {null = setmetatable({}, {__tostring = function() return "null" end})}
do
    local escapes = {['"'] = '"', ['\\'] = '\\', ['/'] = '/', b = '\b', f = '\f', n = '\n', r = '\r', t = '\t'}

    local function skip(s, i)
        local _, e = s:find("^[ \t\r\n]*", i)
        return e + 1
    end

    local function read_string(s, i)
        local out = {}
        i = i + 1
        while true do
            local c = s:sub(i, i)
            assert(c ~= "", "an unterminated string")
            if c == '"' then
                return table.concat(out), i + 1
            elseif c == "\\" then
                local e = s:sub(i + 1, i + 1)
                if e == "u" then
                    local cp = tonumber(s:sub(i + 2, i + 5), 16)
                    i = i + 6
                    if cp >= 0xD800 and cp <= 0xDBFF and s:sub(i, i + 1) == "\\u" then
                        cp = 0x10000 + (cp - 0xD800) * 0x400 + (tonumber(s:sub(i + 2, i + 5), 16) - 0xDC00)
                        i = i + 6
                    end
                    out[#out + 1] = utf8.char(cp)
                else
                    out[#out + 1] = assert(escapes[e], "a bad escape")
                    i = i + 2
                end
            else
                local j = s:find('["\\]', i)
                assert(j, "an unterminated string")
                out[#out + 1] = s:sub(i, j - 1)
                i = j
            end
        end
    end

    local read_value

    local function read_list(s, i, close, read_item)
        i = skip(s, i + 1)
        if s:sub(i, i) == close then
            return i + 1
        end
        while true do
            i = skip(s, read_item(i))
            local c = s:sub(i, i)
            if c == close then
                return i + 1
            end
            assert(c == ",", "expected , at " .. i)
            i = i + 1
        end
    end

    function read_value(s, i)
        i = skip(s, i)
        local c = s:sub(i, i)
        if c == "{" then
            local object = {}
            local after = read_list(s, i, "}", function(at)
                local key, j = read_string(s, skip(s, at))
                j = skip(s, j)
                assert(s:sub(j, j) == ":", "expected : at " .. j)
                local value
                value, j = read_value(s, j + 1)
                object[key] = value
                return j
            end)
            return object, after
        elseif c == "[" then
            local array = {}
            local after = read_list(s, i, "]", function(at)
                local value, j = read_value(s, at)
                array[#array + 1] = value
                return j
            end)
            return array, after
        elseif c == '"' then
            return read_string(s, i)
        elseif s:sub(i, i + 3) == "true" then
            return true, i + 4
        elseif s:sub(i, i + 4) == "false" then
            return false, i + 5
        elseif s:sub(i, i + 3) == "null" then
            return Json.null, i + 4
        end
        local number = s:match("^-?%d+%.?%d*[eE]?[-+]?%d*", i)
        assert(number and number ~= "", "unexpected " .. c .. " at " .. i)
        return tonumber(number), i + #number
    end

    function Json.decode(s)
        local value, i = read_value(s, 1)
        assert(skip(s, i) > #s, "text after the answer")
        return value
    end
end

-- ── Running the program ─────────────────────────────────────────────────

--- @p args run through the program, with @p input as its standard input
--- when given: its output lines (with its error lines when @p errors), and
--- its exit code.
local function run(args, input, errors)
    local parts = {'"' .. program() .. '"'}
    for _, arg in ipairs(args) do
        parts[#parts + 1] = '"' .. arg:gsub('"', '\\"') .. '"'
    end
    local command = table.concat(parts, " ")
    if input then
        local path = scratch("input.txt")
        local file = assert(io.open(path, "wb"))
        file:write(input)
        file:close()
        command = command .. ' < "' .. path .. '"'
    end
    command = command .. (errors and " 2>&1" or (windows() and " 2>NUL" or " 2>/dev/null"))
    local pipe = assert(io.popen(windows() and ('"' .. command .. '"') or command, "r"))
    local lines = {}
    for line in pipe:lines() do
        lines[#lines + 1] = line
    end
    local _, _, code = pipe:close()
    return lines, code
end

--- Every answer each verb gave, as it gave it, for the recordings.
local answers = {}

--- `kaiwa_cli <verb> --json [extra] <text>`: the answer, read; it is
--- recorded under the verb.
local function ask(verb, text, extra)
    local args = {verb, "--json"}
    for _, arg in ipairs(extra or {}) do
        args[#args + 1] = arg
    end
    args[#args + 1] = text
    local lines, code = run(args)
    lu.assertEquals(#lines, 1, verb .. " " .. text .. " answers one line")
    answers[verb] = answers[verb] or {}
    table.insert(answers[verb], lines[1])
    return Json.decode(lines[1]), code
end

--- tests/data/cli/<name>.json: the answers recorded under @p name, as one
--- JSON array, an answer a line.
local function write_recording(name)
    local file = assert(io.open("tests/data/cli/" .. name .. ".json", "wb"))
    file:write("[\n", table.concat(answers[name], ",\n"), "\n]\n")
    file:close()
end

local function field_list(items, field)
    local out = {}
    for _, item in ipairs(items) do
        out[#out + 1] = item[field]
    end
    return out
end

-- ── The program ─────────────────────────────────────────────────────────

function test_HelpAndVersionAndExitCodes()
    if not ready() then
        return
    end
    local help = table.concat(run({"--help"}), "\n")
    for _, verb in ipairs(VERBS) do
        lu.assertStrContains(help, "  " .. verb .. " ", false, verb .. " is in --help")
    end
    lu.assertStrContains(table.concat(run({"lemma", "--help"}), "\n"), "Example: kaiwa_cli lemma ")

    local version = run({"--version"})
    lu.assertStrMatches(version[1], "kaiwa_cli %d+%.%d+%.%d+")

    local _, unknown = run({"frobnicate", "x"})
    lu.assertEquals(unknown, 2, "a verb the tool does not have is a usage error")

    -- No corpus where one is named: 3, and the answer says what to fetch.
    local nowhere = scratch("nowhere.db3")
    os.remove(nowhere)
    local lines, code = run({"--corpus", nowhere, "lemma", "--json", "食べた"})
    lu.assertEquals(code, 3)
    lu.assertEquals(#lines, 1)
    answers.errors = {lines[1]}
    local answer = Json.decode(lines[1])
    lu.assertEquals(answer.v, 1)
    lu.assertEquals(answer.ok, false)
    lu.assertEquals(answer.error.code, "no_corpus")
    lu.assertStrContains(answer.error.message, "dict fetch-corpus")

    -- Text that is not UTF-8 is answered, as an error, and the next line
    -- is read (exit 1: not every line was answered).
    local bad, badCode = run({"split", "--json"}, "\xE9\xA3\n食べた\n")
    lu.assertEquals(badCode, 1)
    lu.assertEquals(#bad, 2)
    table.insert(answers.errors, bad[1])
    lu.assertEquals(Json.decode(bad[1]).error.code, "bad_text")
    lu.assertEquals(Json.decode(bad[2]).ok, true)
    write_recording("errors")
end

function test_GroupsAndAliases()
    if not ready() then
        return
    end
    -- The management commands are groups; the flags they replaced still
    -- work, each saying on its error output what it is now.
    local listed = run({"dict", "list"})
    lu.assertStrContains(table.concat(listed, "\n"), "JMDICT")
    local aliased = run({"--list-dicts"}, nil, true)
    local said = table.concat(aliased, "\n")
    lu.assertStrContains(said, "kaiwa_cli: --list-dicts is now 'kaiwa_cli dict list'")
    for _, line in ipairs(listed) do
        lu.assertStrContains(said, line)
    end
    -- The suites run through `script`.
    local suite, code = run({"script", "tests/lua/test_modules.lua"})
    lu.assertEquals(code, 0)
    lu.assertStrContains(table.concat(suite, "\n"), "OK")
    -- A conversion prints its result, and only that.
    lu.assertEquals(run({"convert", "--hiragana", "taberu"}), {"たべる"})
end

function test_LinesOfTheStandardInput()
    if not ready() then
        return
    end
    -- CR LF, an empty line answered as empty, a last line without its
    -- newline answered too: a file, read as a verb reads it.
    local lines, code = run({"lemma", "--json"}, "食べた\r\n\r\n読める")
    lu.assertEquals(code, 0)
    lu.assertEquals(#lines, 3)
    lu.assertEquals(Json.decode(lines[1]).result.lemma, "食べる")
    local empty = Json.decode(lines[2])
    lu.assertEquals(empty.ok, true)
    lu.assertEquals(empty.result.word, "")
    lu.assertEquals(Json.decode(lines[3]).result.lemma, "読む")
end

-- ── The verbs ───────────────────────────────────────────────────────────

function test_Split()
    if not ready() then
        return
    end
    -- The words the overlay shows, each with the dictionary form a click
    -- looks up: the scan keeps 勉強しています whole, under 勉強.
    local answer = ask("split", "勉強しています")
    lu.assertEquals(answer.ok, true)
    lu.assertEquals(#answer.result.words, 1)
    local word = answer.result.words[1]
    lu.assertEquals({word.text, word.start, word["end"], word.base, word.known}, {"勉強しています", 0, 7, "勉強", true})

    -- Text no word takes is one unknown run between the words, as the strip
    -- shows it (Segmenter::words): 、JLPT, 「0.
    answer = ask("split", "彼が来たら、JLPTで「0点」")
    local words = answer.result.words
    lu.assertEquals(field_list(words, "text"), {"彼", "が", "来たら", "、JLPT", "で", "「0", "点", "」"})
    lu.assertEquals(words[3].base, "来る")
    lu.assertEquals(words[1].base, "彼")
    -- Offsets in codepoints, end to end over the line.
    local at = 0
    for _, w in ipairs(words) do
        lu.assertEquals(w.start, at, w.text)
        at = w["end"]
    end
    lu.assertEquals(at, utf8.len("彼が来たら、JLPTで「0点」"))
    for _, w in ipairs(words) do
        lu.assertEquals(w.base ~= nil, w.known, w.text .. ": a base exactly when known")
    end
    write_recording("split")
end

function test_Analyze()
    if not ready() then
        return
    end
    local answer = ask("analyze", "食べさせられた")
    local units = answer.result.units
    lu.assertEquals(field_list(units, "surface"), {"食べ", "させ", "られ", "た"})
    lu.assertEquals(field_list(units, "lemma"), {"食べる", "させる", "られる", "た"})
    lu.assertEquals(units[1].reading, "タベル")
    lu.assertEquals(units[1].pos, "動詞")
    lu.assertEquals(units[1].conjugation.type, "下一段-バ行")
    lu.assertEquals({units[4].start, units[4]["end"]}, {6, 7})
    lu.assertNil(answer.result.readings, "readings only when asked")

    -- A noun does not conjugate; a symbol has no reading.
    answer = ask("analyze", "猫。")
    lu.assertNil(answer.result.units[1].conjugation)
    lu.assertNil(answer.result.units[2].reading)

    -- The near readings, cheapest first; the first is the analysis.
    answer = ask("analyze", "せず", {"--readings", "8000"})
    local readings = answer.result.readings
    lu.assertTrue(#readings >= 2)
    lu.assertEquals(field_list(readings[1].units, "lemma"), field_list(answer.result.units, "lemma"))
    for i = 2, #readings do
        lu.assertTrue(readings[i].cost >= readings[i - 1].cost)
        lu.assertTrue(readings[i].cost - readings[1].cost <= 8000)
    end
    -- する in the dictionary's spelling, where UniDic writes 為る.
    local spelled = false
    for _, reading in ipairs(readings) do
        if reading.units[1].lemma == "する" then
            spelled = true
        end
    end
    lu.assertTrue(spelled, "the reading as する is among them")
    write_recording("analyze")
end

function test_LemmaAndExplain()
    if not ready() then
        return
    end
    local answer = ask("lemma", "読める")
    lu.assertEquals(answer.result, {word = "読める", lemma = "読む", by_the_book = true, headword = true})
    answer = ask("lemma", "来させる")
    lu.assertEquals(answer.result.lemma, "来る")
    lu.assertEquals(answer.result.headword, false)
    answer = ask("lemma", "食べた")
    lu.assertEquals(answer.result, {word = "食べた", lemma = "食べる", by_the_book = false, headword = false})
    write_recording("lemma")

    answer = ask("explain", "したり")
    lu.assertEquals(answer.result.word, "したり")
    lu.assertEquals(answer.result.best, "する")
    local found = nil
    for _, chain in ipairs(answer.result.chains) do
        if chain.base == "する" then
            found = chain
        end
    end
    lu.assertNotNil(found, "したり reaches する")
    lu.assertEquals(found.rules, {"tari", "ta"})
    lu.assertEquals(found.classes, {"vs"})
    lu.assertEquals(found.validated, true)
    lu.assertEquals(found.grammar, {tense = "past", polarity = "positive", formality = "plain"})
    -- The voice, when a chain has one.
    answer = ask("explain", "食べられた")
    local voiced = false
    for _, chain in ipairs(answer.result.chains) do
        if chain.base == "食べる" and chain.grammar.voice then
            voiced = true
        end
    end
    lu.assertTrue(voiced, "食べられた reaches 食べる with a voice")
    write_recording("explain")
end

function test_GrammarNeedsNoCorpus()
    if not ready() then
        return
    end
    local nowhere = scratch("no_corpus.db3")
    os.remove(nowhere)
    local lines, code = run({"grammar", "--json", "--corpus", nowhere, "行かなければならない"})
    lu.assertEquals(code, 0)
    local answer = Json.decode(lines[1])
    lu.assertEquals(answer.ok, true)
    lu.assertEquals(answer.result.patterns[1].id, "obligation")
    lu.assertNil(io.open(nowhere, "rb"), "nothing is created where the corpus is not")
    -- explain too: its chains, unvalidated.
    lines, code = run({"explain", "--json", "--corpus", nowhere, "したり"})
    lu.assertEquals(code, 0)
    answer = Json.decode(lines[1])
    lu.assertTrue(#answer.result.chains > 0)
    lu.assertNil(answer.result.chains[1].validated, "nothing to validate with")
end

function test_GrammarAndConjugate()
    if not ready() then
        return
    end
    local answer = ask("grammar", "行かなければならない")
    lu.assertEquals(#answer.result.patterns, 1)
    local pattern = answer.result.patterns[1]
    lu.assertEquals({pattern.id, pattern.start, pattern["end"], pattern.matched},
        {"obligation", 2, 10, "なければならない"})
    lu.assertStrContains(pattern.name, "なければならない")
    lu.assertStrContains(pattern.meaning, "must")
    write_recording("grammar")

    answer = ask("conjugate", "食べる")
    lu.assertEquals(answer.result.word, "食べる")
    lu.assertEquals(answer.result.class, "Ichidan verb")
    lu.assertEquals(answer.result.stored, true)
    local forms = {}
    for _, row in ipairs(answer.result.rows) do
        forms[row.label] = row.form
    end
    lu.assertEquals(forms["plain past"], "食べた")
    lu.assertEquals(forms["te-form"], "食べて")
    answer = ask("conjugate", "来る")
    lu.assertEquals(answer.result.class, "Irregular verb")
    lu.assertEquals(answer.result.rows[2].form, "来た")
    -- An inflected form is the table of its dictionary form.
    answer = ask("conjugate", "食べました")
    lu.assertEquals(answer.result.word, "食べる")
    write_recording("conjugate")
end

function test_LookupAndExamples()
    if not ready() then
        return
    end
    local answer = ask("lookup", "食べる")
    lu.assertEquals(answer.licence.name, "JMdict")
    lu.assertStrContains(answer.licence.attribution, "CC BY-SA 4.0")
    local entry = answer.result.entries[1]
    lu.assertEquals(entry.headwords[1], "食べる")
    lu.assertEquals(entry.readings, {"たべる"})
    lu.assertEquals(entry.common, true)
    lu.assertStrContains(table.concat(entry.pos, "|"), "Ichidan verb")
    lu.assertStrContains(table.concat(entry.senses[1].glosses, "|"), "to eat")
    -- By its reading too, and no more than asked.
    answer = ask("lookup", "たべる", {"--limit", "1"})
    lu.assertEquals(#answer.result.entries, 1)
    lu.assertEquals(answer.result.entries[1].id, entry.id)
    write_recording("lookup")

    answer = ask("examples", "食べる", {"--limit", "3"})
    lu.assertEquals(answer.licence.name, "Tatoeba")
    lu.assertEquals(#answer.result.examples, 3)
    for _, example in ipairs(answer.result.examples) do
        lu.assertStrContains(example.text, "食べ")
        lu.assertEquals(type(example.id), "number")
        lu.assertEquals(example.translation ~= nil, example.translation_id ~= nil)
    end
    write_recording("examples")
end

os.exit(lu.LuaUnit.run())
