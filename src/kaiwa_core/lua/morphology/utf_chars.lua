--[[
  UTF8/32 helpers
  ]] --
  
local utf8 = require("utf8")
local CharManipulator = {}

function CharManipulator.getPostfix(str, numberOfChars)
    local len = numberOfChars or 1
    local startPos = utf8.offset(str, len * -1)
    return str:sub(startPos)
end

function CharManipulator.getPrefix(str, numberOfChars)
    local len = numberOfChars or 1
    local startPos = utf8.offset(str, len * -1)
    return str:sub(startPos)
end

function CharManipulator.toString32(str)
    local utf32String = {}
    for _, codePoint in utf8.codes(str) do
        table.insert(utf32String, codePoint)
    end
    return utf32String
end

function CharManipulator.fromString32(utf32String)
    return utf8.char(table.unpack(utf32String))
end

function CharManipulator.Utf8to32(utf8str)
    assert(type(utf8str) == "string")
    local res, seq, val = {}, 0, nil
    for i = 1, #utf8str do
        local c = string.byte(utf8str, i)
        if seq == 0 then
            table.insert(res, val)
            seq =
                c < 0x80 and 1 or c < 0xE0 and 2 or c < 0xF0 and 3 or c < 0xF8 and 4 or -- c < 0xFC and 5 or c < 0xFE and 6 or
                    error("invalid UTF-8 character sequence")
            val = bit32.band(c, 2 ^ (8 - seq) - 1)
        else
            val = bit32.bor(bit32.lshift(val, 6), bit32.band(c, 0x3F))
        end
        seq = seq - 1
    end
    table.insert(res, val)
    table.insert(res, 0)
    return res
end

return CharManipulator
