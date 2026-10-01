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

return CharManipulator
