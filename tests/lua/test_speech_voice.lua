--[[
    The Japanese-voice policy (spec 022, US5), without a registry.

    What is tested here is everything the user actually experiences: which of
    the three answers a PC gets, and what it is told. The registry reads and
    the elevated launch are C++ and are exercised by using the feature; the
    DECISION between "you need to download a voice" and "you already have one,
    it is just out of reach" is the part that would be wrong silently — a user
    sent to download something they own would simply be confused, and nothing
    would look broken.

    Run: KAIWA_CLI --script tests/lua/test_speech_voice.lua
]]

local lu = require('LuaUnit')
local SpeechVoice = require("SpeechVoice")

local function voice(name, language)
    return { name = name, language = language }
end

--- The measured state of the development machine, 2026-09-05.
local ENGLISH_AND_RUSSIAN = {
    voice("Microsoft David Desktop", "en"),
    voice("Microsoft Zira Desktop", "en"),
    voice("Microsoft Irina Desktop", "ru"),
}

TestHasJapanese = {}

function TestHasJapanese:testFindsIt()
    lu.assertTrue(SpeechVoice.hasJapanese({ voice("Microsoft Haruka Desktop", "ja") }))
    lu.assertTrue(SpeechVoice.hasJapanese({ voice("Haruka", "ja-JP") }))
    lu.assertTrue(SpeechVoice.hasJapanese({ voice("Haruka", "ja_JP") }))
    lu.assertTrue(SpeechVoice.hasJapanese({ voice("Haruka", "JA-JP") }))
    -- The registry's own form, for a voice whose attributes would not resolve.
    lu.assertTrue(SpeechVoice.hasJapanese({ voice("Haruka", "411") }))
end

function TestHasJapanese:testDoesNotInventOne()
    lu.assertFalse(SpeechVoice.hasJapanese(ENGLISH_AND_RUSSIAN))
    lu.assertFalse(SpeechVoice.hasJapanese({}))
    lu.assertFalse(SpeechVoice.hasJapanese(nil))
    -- Javanese is not Japanese. A prefix match would have taken it.
    lu.assertFalse(SpeechVoice.hasJapanese({ voice("Some voice", "jav-ID") }))
end

TestStatus = {}

function TestStatus:testReadyWhenSapiHasIt()
    local status = SpeechVoice.statusFrom({ voice("Haruka", "ja-JP") }, {})
    lu.assertEquals(status, "ready")
end

function TestStatus:testHiddenWhenOnlyOneCoreHasIt()
    -- The case that makes three states necessary. Windows installed the
    -- voice into its newer store; SAPI5, which is what KaiwaLens speaks
    -- through, cannot see it. Telling this user to download a voice would
    -- send them after something they already own.
    local status = SpeechVoice.statusFrom(ENGLISH_AND_RUSSIAN, { voice("Microsoft Nanami", "ja-JP") })
    lu.assertEquals(status, "hidden")
end

function TestStatus:testMissingWhenNeitherStoreHasIt()
    local status = SpeechVoice.statusFrom(ENGLISH_AND_RUSSIAN, ENGLISH_AND_RUSSIAN)
    lu.assertEquals(status, "missing")
end

function TestStatus:testEmptyMachineIsMissingNotAnError()
    lu.assertEquals(SpeechVoice.statusFrom({}, {}), "missing")
end

TestWording = {}

function TestWording:testEveryStatusSaysWhatCanBeDone()
    -- Constitution IV: a message that only states a problem is unfinished.
    for _, status in ipairs({ "ready", "hidden", "missing" }) do
        local message = SpeechVoice.message(status)
        lu.assertIsString(message)
        lu.assertTrue(#message > 0, "empty message for " .. status)
    end
    lu.assertStrContains(SpeechVoice.message("missing"), "administrator")
    lu.assertStrContains(SpeechVoice.message("hidden"), "administrator")
end

function TestWording:testOnlyTheFixableStatesOfferAButton()
    lu.assertNil(SpeechVoice.actionLabel("ready"))
    lu.assertIsString(SpeechVoice.actionLabel("hidden"))
    lu.assertIsString(SpeechVoice.actionLabel("missing"))
end

function TestWording:testPendingNeverClaimsItIsInstalled()
    -- The work runs in an elevated process this one cannot watch. Saying
    -- "installed" would be a claim the user disproves a minute later.
    for _, status in ipairs({ "hidden", "missing" }) do
        local message = SpeechVoice.pendingMessage(status)
        lu.assertStrContains(message, "restart")
        lu.assertNil(message:lower():find("installed"), "pendingMessage claims completion: " .. message)
    end
end

function TestWording:testRefusalIsTreatedAsAChoice()
    -- Dismissing the administrator prompt is a decision, not a fault, and
    -- the user is left with the manual route rather than an error.
    local message = SpeechVoice.refusedMessage()
    lu.assertStrContains(message, "Settings")
    lu.assertNil(message:lower():find("error"))
end

TestHostAbsent = {}

function TestHostAbsent:testStatusWithoutTheHostIsMissingNotACrash()
    -- This very test runs without SpeechHost registered on a non-Windows
    -- build. A missing capability is a status, not an exception.
    lu.assertEquals(SpeechVoice.statusFrom(nil, nil), "missing")
end

os.exit(lu.LuaUnit.run())
