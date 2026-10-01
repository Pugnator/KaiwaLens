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

-- Spec 032 T017: Linux and the Mac, where the learner installs the voice.
TestOtherSystems = {}

local UBUNTU_2604 = 'PRETTY_NAME="Ubuntu 26.04 LTS"\nNAME="Ubuntu"\nVERSION_ID="26.04"\nID=ubuntu\nID_LIKE=debian\n'
local UBUNTU_2404 = 'NAME="Ubuntu"\nVERSION_ID="24.04"\nID=ubuntu\n'
local FEDORA = 'NAME="Fedora Linux"\nVERSION_ID=42\nID=fedora\n'

function TestOtherSystems:testOsReleaseIsRead()
    local r = SpeechVoice.parseOsRelease(UBUNTU_2604)
    lu.assertEquals(r.id, "ubuntu")
    lu.assertEquals(r.version, "26.04")
    lu.assertEquals(SpeechVoice.parseOsRelease(nil).id, "")
end

function TestOtherSystems:testUbuntuNamesItsPackages()
    lu.assertStrContains(SpeechVoice.linuxPackages(UBUNTU_2604, "no-japanese-voice"), "speech-dispatcher-openjtalk")
    -- 24.04 has the module inside speech-dispatcher already.
    lu.assertNotStrContains(SpeechVoice.linuxPackages(UBUNTU_2404, "no-japanese-voice"), "speech-dispatcher-openjtalk")
    lu.assertStrContains(SpeechVoice.linuxPackages(UBUNTU_2404, "no-japanese-voice"), "open-jtalk")
end

function TestOtherSystems:testWithoutTheServiceItComesFirst()
    local p = SpeechVoice.linuxPackages(UBUNTU_2604, "no-speech-service")
    lu.assertEquals(p:sub(1, #"speech-dispatcher "), "speech-dispatcher ")
end

function TestOtherSystems:testAnUnlistedDistributionGetsTheManualRoute()
    lu.assertEquals(SpeechVoice.linuxPackages(FEDORA, "no-japanese-voice"), "")
    lu.assertEquals(SpeechVoice.platformStatus("linux", "no-japanese-voice", FEDORA), "missing_linux_manual")
    lu.assertStrContains(SpeechVoice.MANUAL_URL, "LINUX.md")
end

function TestOtherSystems:testStatusPerSystem()
    lu.assertEquals(SpeechVoice.platformStatus("linux", "", UBUNTU_2604), "ready")
    lu.assertEquals(SpeechVoice.platformStatus("linux", "no-japanese-voice", UBUNTU_2604), "missing_linux")
    lu.assertEquals(SpeechVoice.platformStatus("macos", "no-japanese-voice", ""), "missing_macos")
    lu.assertEquals(SpeechVoice.platformStatus("macos", nil, ""), "ready")
end

os.exit(lu.LuaUnit.run())
