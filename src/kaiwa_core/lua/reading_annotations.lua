-- Optional annotation scripts; called on the background worker (spec 052).
-- Reuse the existing kana bindings: no second transliteration catalogue.
local Readings = {}

function Readings.annotation(surface, reading, mode)
    if mode == "off" then return "" end
    if mode ~= "romaji" and mode ~= "kiriji" then return reading end
    local source = reading
    if source == "" then
        -- Kana anchors and inflected tails need Latin/Cyrillic readings too.
        if surface == "" then return "" end
        for _, cp in utf8.codes(surface) do
            if not isJHiragana(cp) and not isJKatakana(cp) then return "" end
        end
        source = surface
    end
    if mode == "kiriji" then return toKiriji(source) end
    return toRomaji(source, RomanizationTypes().Hepburn)
end

return Readings
