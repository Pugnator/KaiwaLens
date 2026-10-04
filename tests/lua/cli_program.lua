-- ============================================================================
-- cli_program.lua - running the built kaiwa_cli from a suite, and reading its
-- JSON (spec 038). Not a suite: test_cli_verbs and test_cli_serve load it,
-- each for its own scratch files, so the two can run at once:
--
--     local cli = dofile("tests/lua/cli_program.lua")("verbs")
--
-- KAIWA_CLI names the program (default build/bin/kaiwa_cli.exe, or
-- build/bin/kaiwa_cli elsewhere).
-- ============================================================================

-- ── A JSON reader and writer for answers and requests ───────────────────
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

    --- @p s as a JSON string, quoted.
    function Json.quote(s)
        return '"' .. s:gsub('[%c"\\]', function(c)
            for name, char in pairs(escapes) do
                if char == c and name ~= "/" then
                    return "\\" .. name
                end
            end
            return string.format("\\u%04x", c:byte())
        end) .. '"'
    end
end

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

return function(suite)
    local cli = {Json = Json, program = program}

    --- A file of this suite's own in the temporary folder.
    function cli.scratch(name)
        local dir = os.getenv("TEMP") or os.getenv("TMPDIR") or "/tmp"
        return dir .. (windows() and "\\" or "/") .. "kaiwa_cli_" .. suite .. "_" .. name
    end

    --- Whether the suite can run: the dictionaries and the program are there.
    function cli.ready()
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

    --- @p args run through the program, with @p input as its standard
    --- input when given: its output lines (with its error lines when
    --- @p errors), and its exit code.
    function cli.run(args, input, errors)
        local parts = {'"' .. program() .. '"'}
        for _, arg in ipairs(args) do
            parts[#parts + 1] = '"' .. arg:gsub('"', '\\"') .. '"'
        end
        local command = table.concat(parts, " ")
        if input then
            local path = cli.scratch("input.txt")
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

    --- tests/data/cli/<name>.json: @p answers, as the program wrote them, as
    --- one JSON array with an answer a line (tools/check_engine_cli.py).
    function cli.record(name, answers)
        local file = assert(io.open("tests/data/cli/" .. name .. ".json", "wb"))
        file:write("[\n", table.concat(answers, ",\n"), "\n]\n")
        file:close()
    end

    return cli
end
