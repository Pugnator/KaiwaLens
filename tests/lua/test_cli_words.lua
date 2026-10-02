-- ============================================================================
-- test_cli_words.lua - the command-line program prints what the strip shows
-- (spec 034 US4, SC-008; contracts/analyser-boundary.md).
--
-- For each line test_scan_segment is about, kaiwa_cli --tokenize must print
-- the words Stemmer.segment gives, each with its dictionary form: the base
-- the scan validated it with (来たら -> 来る), "(known)" when it is its own,
-- "(unknown)" when the dictionary does not have it. Needs the dictionaries;
-- skips without them. KAIWA_CLI names the program (default
-- build/bin/kaiwa_cli.exe, or build/bin/kaiwa_cli elsewhere).
--
-- Run from the repository root: kaiwa_cli --script tests/lua/test_cli_words.lua
-- ============================================================================
local lu = require('LuaUnit')

package.preload["Stemmer"] = function()
    return dofile("src/kaiwa_core/lua/inflection/stemmer.lua")
end
package.preload["Inflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/main.lua")
end
package.preload["GodanInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/godan.lua")
end
package.preload["IchidanInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/ichidan.lua")
end
package.preload["IrregularInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/irregular.lua")
end
package.preload["IAdjectiveInflector"] = function()
    return {}
end
package.preload["NaAdjectiveInflector"] = function()
    return {}
end
package.preload["JapaneseTransforms"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/transforms_ja.lua")
end
package.preload["Deinflector"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/main.lua")
end
local stemmer = require("Stemmer")

-- test_scan_segment's lines, read here against the real dictionaries.
local LINES = {
    "柿を3～4個食べたら",
    "所です",
    "元気になる",
    "なることがある？",
    "勉強しています",
    "JLPTで「0点」になることがある？",
    "グレズリーが来た",
}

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

--- What kaiwa_cli --tokenize prints for @p line, as "word\tform" lines.
local function printed(line)
    local quoted = '"' .. line:gsub('"', '\\"') .. '"'
    local command = '"' .. program() .. '" --tokenize ' .. quoted .. (windows() and " 2>NUL" or " 2>/dev/null")
    local pipe = assert(io.popen(windows() and ('"' .. command .. '"') or command, "r"))
    local out = {}
    for row in pipe:lines() do
        local word, form = row:match("^([^\t%[]+)\t([^\t]+)\t")
        if word then
            out[#out + 1] = word .. "\t" .. form
        end
    end
    pipe:close()
    return out
end

--- What the strip shows for @p line, in the same shape.
local function shown(line)
    local out = {}
    for _, word in ipairs(stemmer.segment(line)) do
        local form = "(unknown)"
        if word.known then
            form = (word.base and word.base ~= "" and word.base ~= word.text) and word.base or "(known)"
        end
        out[#out + 1] = word.text .. "\t" .. form
    end
    return out
end

function test_TheProgramPrintsWhatTheStripShows()
    if not ready() then
        return
    end
    for _, line in ipairs(LINES) do
        lu.assertEquals(printed(line), shown(line), line)
    end
end

function test_AFormOfAWordPrintsItsDictionaryForm()
    if not ready() then
        return
    end
    lu.assertEquals(printed("彼が来たら"), {"彼\t(known)", "が\t(known)", "来たら\t来る"})
end

os.exit(lu.LuaUnit.run())
