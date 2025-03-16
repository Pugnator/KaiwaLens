local utf8 = require("utf8")

Numerals = {}
Numerals.__index = Numerals
local jDigits = {
    ["0"] = "零",
    ["1"] = "一",
    ["2"] = "二",
    ["3"] = "三",
    ["4"] = "四",
    ["5"] = "五",
    ["6"] = "六",
    ["7"] = "七",
    ["8"] = "八",
    ["9"] = "九"
}

local powerOfMyriad = {
    [3] = "千",
    [4] = "万",
    [8] = "億",
    [12] = "兆",
    [16] = "京",
    [20] = "垓",
    [24] = "𥝱",
    [28] = "穣",
    [32] = "溝",
    [36] = "澗",
    [40] = "正",
    [44] = "載",
    [48] = "極",
    [52] = "恒河沙",
    [56] = "阿僧祇",
    [60] = "那由他",
    [64] = "不可思議",
    [68] = "無量大数"
}

function reverseUtf8String(str)
    local reversed = ""
    local charTable = {}
    for _, char in utf8.codes(str) do
        table.insert(charTable, utf8.char(char))
    end
    for i = #charTable, 1, -1 do
        reversed = reversed .. charTable[i]
    end

    return reversed
end

function utf8.sub(s, i, j)
    i = utf8.offset(s, i)
    j = utf8.offset(s, j + 1) - 1
    return string.sub(s, i, j)
end

function Numerals:numberToKanjiString(num)
    if type(num) ~= "number" then
        error("numberToKanjiString: num must be a number")
    end

    if num == 0 then
        return jDigits["0"]
    end

    local digitCounter = 0
    local totalRank = 0
    local inputStr = tostring(num)
    if #inputStr > 68 then
        error("numberToKanjiString: num must be less than 68 digits")
    end

    local outString = ""

    for i = #inputStr, 1, -1 do
        local char = inputStr:sub(i, i)
        if digitCounter == 0 and char ~= "0" then
            outString = outString .. jDigits[char]
        end
        if digitCounter == 1 and char ~= "0" then
            outString = outString .. "十"
            if char ~= "1" then
                outString = outString .. jDigits[char]
            end
        end
        if digitCounter == 2 and char ~= "0" then
            outString = outString .. "百"
            if char ~= "1" then
                outString = outString .. jDigits[char]
            end
        end
        if digitCounter == 3 and char ~= "0" then
            outString = outString .. "千"
            if char ~= "1" then
                outString = outString .. jDigits[char]
            end
        end
        if digitCounter == 4 then
            outString = outString .. powerOfMyriad[totalRank]
            if char ~= "0" and char ~= "1" then
                outString = outString .. jDigits[char]
            end
        end
        if digitCounter == 4 then
            digitCounter = 1
        else
            digitCounter = digitCounter + 1
        end

        totalRank = totalRank + 1
    end

    if num > 2000 and totalRank >= 4 then
        -- If 千 sen does not directly precede the name of powers of myriad 
        -- or if numbers are lower than 2,000, attaching 一 ichi is optional.
        local lastCharStart = utf8.sub(outString, -1, 1)
        if outString:sub(utf8.offset(outString, -1)) == "千" then
            local precedingChar = utf8.sub(outString, -2, 1)
            for _, value in pairs(powerOfMyriad) do
                if precedingChar == value then
                    outString = outString .. "一"
                    return reverseUtf8String(outString)
                end
            end
        end

        -- If the ending is a myriad then attach 一 ichi
        for _, value in pairs(powerOfMyriad) do
            if lastCharStart == value then
                outString = outString .. "一"
                return reverseUtf8String(outString)
            end
        end
    end
    return reverseUtf8String(outString)
end

return Numerals
