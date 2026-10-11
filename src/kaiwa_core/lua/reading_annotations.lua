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

return Readings
