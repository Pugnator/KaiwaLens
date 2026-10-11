-- Optional annotation scripts; called on the background worker (spec 052).
-- Reuse the existing kana bindings: no second transliteration catalogue.
local Readings = {}

local function kanaOnly(surface)
    if surface == "" then return false end
    for _, cp in utf8.codes(surface) do
        if not isJHiragana(cp) and not isJKatakana(cp) then return false end
    end
    return true
end

function Readings.annotation(surface, reading, mode, coverage)
    if mode == "off" then return "" end
    if coverage == "kanji" and (reading == "" or kanaOnly(surface)) then return "" end
    if mode ~= "romaji" and mode ~= "kiriji" and coverage ~= "all" then return reading end
    local source = reading
    if source == "" then
        -- Kana anchors and inflected tails need Latin/Cyrillic readings too.
        if not kanaOnly(surface) then return "" end
        source = surface
    end
    if mode ~= "romaji" and mode ~= "kiriji" then return source end
    if mode == "kiriji" then return toKiriji(source) end
    return toRomaji(source, RomanizationTypes().Hepburn)
end


-- Sentence context disambiguates grammatical kana from dictionary homonyms.
-- One marker per codepoint; fail open if the analyser cannot spell the input.
function Readings.grammarMask(text)
    if type(Morph) ~= "table" or type(Morph.analyze) ~= "function" then return "" end
    local ok, units = pcall(Morph.analyze, text)
    if not ok or type(units) ~= "table" then return "" end
    local masks, cursor = {}, 1
    local grammatical = {["助詞"] = true, ["助動詞"] = true,
                         ["記号"] = true, ["補助記号"] = true}
    for _, unit in ipairs(units) do
        if type(unit.surface) ~= "string" or unit.surface == "" then return "" end
        local start = text:find(unit.surface, cursor, true)
        if not start then return "" end
        local gap = text:sub(cursor, start - 1)
        if gap:find("%S") then return "" end
        masks[#masks + 1] = string.rep("l", utf8.len(gap))
        cursor = start + #unit.surface
        masks[#masks + 1] = string.rep(unit.found ~= false and grammatical[unit.pos] and "g" or "l",
                                      utf8.len(unit.surface))
    end
    local tail = text:sub(cursor)
    if tail:find("%S") then return "" end
    masks[#masks + 1] = string.rep("l", utf8.len(tail))
    return table.concat(masks)
end

function Readings.inlineMeaning(mask, first, last, gloss)
    -- Suppress only wholly grammatical tokens: a verb with an auxiliary tail
    -- still carries a lexical meaning. Unknown analyses retain dictionary data.
    local span = mask:sub(first + 1, last)
    if last > first and #span == last - first and span:match("^g+$") then return "" end
    local brief = gloss:gsub("%b()", ""):match("^[^;,/\n]*") or ""
    return brief:match("^%s*(.-)%s*$")
end

return Readings
