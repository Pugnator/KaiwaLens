--[[
This file contains the request objects for the dictionary module.
The request objects are used to send requests to the dictionary server.

Example usage:

require("SearchRequest")
request = createSearchRequest()
request.stringToSearch = '*' .. r
request.searchInReading = true
local ids = JmdictSearch:search(request)

]] --

function createSearchRequest()
    return {
        stringToSearch = "",
        language = "eng",
        searchInKanji = false,
        searchInKana = false,
        searchInReading = false,
        searchInGlossary = false,
        searchInExamples = false,
    }
end

return createSearchRequest
