--[[
    SpeechVoice — is there a Japanese voice, and what can be done about it
    (spec 022, US5).

    "Hear it" speaks through Windows' own synthesiser (research R10): the
    audio dictionary carries metadata for 2.5% of sentences and no audio at
    all, while a voice can say any word. The catch is that a Japanese voice
    is a Windows language-pack component, not something every PC has — the
    development machine had en-US, en-US and ru-RU and nothing else.

    Two stores, and the difference matters. Windows keeps voices in two
    registry hives: Speech\Voices (SAPI5, which is what KaiwaLens speaks
    through) and Speech_OneCore\Voices (the newer store). They are NOT the
    same set — measured on the development machine, OneCore held Mark and
    Pavel while SAPI5 did not — so a voice can be installed and still be
    invisible to the application. That is why "missing" and "hidden" are
    different answers here, with different fixes.

    Policy lives here; the platform primitives (reading the two hives,
    launching an elevated command, opening Settings) are C++ in the global
    SpeechHost table. The pure half — deciding a status from two lists, and
    the words shown for it — takes nothing from the system, so it is unit
    tested in tests/lua/test_speech_voice.lua without a registry.
]]

local SpeechVoice = {}

--- Windows' LCID for Japanese, which is how the registry records a voice's
--- language. The host resolves it to an ISO code before we see it; the raw
--- value is accepted too, for a voice whose attributes would not resolve.
local JAPANESE = { ["ja"] = true, ["411"] = true, ["0x411"] = true }

--- True when `list` (an array of {name=, language=}) holds a Japanese voice.
--- Matches the language subtag only: "ja-JP", "ja_JP" and "ja" are the same
--- voice, and "jav" (Javanese) is not.
function SpeechVoice.hasJapanese(list)
    if type(list) ~= "table" then
        return false
    end
    for _, voice in ipairs(list) do
        local language = tostring(voice.language or ""):lower()
        local subtag = language:match("^(%a+)") or language
        if JAPANESE[subtag] or JAPANESE[language] then
            return true
        end
    end
    return false
end

--- The three answers, from the two voice stores.
---
---   "ready"   SAPI5 has a Japanese voice. Nothing to do.
---   "hidden"  Windows has one, but only in the OneCore store, so the
---             application cannot reach it. A registry copy fixes that.
---   "missing" Neither store has one. It has to be downloaded.
---
--- Pure: the caller supplies both lists, which is what makes this testable.
function SpeechVoice.statusFrom(sapiVoices, oneCoreVoices)
    if SpeechVoice.hasJapanese(sapiVoices) then
        return "ready"
    end
    if SpeechVoice.hasJapanese(oneCoreVoices) then
        return "hidden"
    end
    return "missing"
end

--- What the popup says. States the fact first, then what the reader can do
--- about it — a message that only names a problem is unfinished.
function SpeechVoice.message(status)
    if status == "ready" then
        return "A Japanese voice is installed. \"Hear it\" reads words aloud with it."
    elseif status == "hidden" then
        return "Windows has a Japanese voice, but only in its newer voice store, where "
            .. "KaiwaLens cannot reach it. Making it visible is one registry change and "
            .. "needs administrator rights."
    end
    return "Windows has no Japanese voice on this PC, so words cannot be read aloud yet. "
        .. "It is a free Windows component: installing it needs administrator rights and "
        .. "an internet connection, and takes a few minutes."
end

--- The button that acts on the status, or nil when there is nothing to do.
function SpeechVoice.actionLabel(status)
    if status == "hidden" then
        return "Make it visible"
    elseif status == "missing" then
        return "Install the Japanese voice"
    end
    return nil
end

--- What to say once the action has been launched. Deliberately not
--- "installed": the work happens in another, elevated process this one
--- cannot watch, and claiming a result we did not see is a lie the user
--- discovers later.
function SpeechVoice.pendingMessage(status)
    if status == "hidden" then
        return "Windows is asking for permission. Once the change is made, restart "
            .. "KaiwaLens and the voice will appear."
    end
    return "Windows is asking for permission, then it downloads the voice. When it has "
        .. "finished, restart KaiwaLens."
end

--- A launch that never started — usually the administrator prompt being
--- dismissed, which is a choice rather than a fault.
function SpeechVoice.refusedMessage()
    return "Nothing was changed. Installing a Windows voice needs administrator rights; "
        .. "you can also do it in Settings > Time & language > Language & region."
end

--[[ ── Linux and the Mac (spec 026 T083, spec 028 T041; spec 032 T017) ──

    On Linux the card speaks through speech-dispatcher and on the Mac through
    AVSpeechSynthesizer. Neither can be given a voice from inside KaiwaLens:
    the learner installs one. What to install is data, by distribution and
    release; the platform only reports whether a voice is there
    ("no-speech-service", "no-japanese-voice" or "" when one is).
]]

--- What to install for a Japanese voice, by distribution id and release.
--- Ubuntu 24.04 ships the Open JTalk module inside speech-dispatcher, so
--- the first package is only needed from 26.04 on. A distribution not
--- listed gets the manual route.
SpeechVoice.LINUX_PACKAGES = {
    ubuntu = {
        ["26.04"] = "speech-dispatcher-openjtalk open-jtalk open-jtalk-mecab-naist-jdic hts-voice-nitech-jp-atr503-m001",
        ["24.04"] = "open-jtalk open-jtalk-mecab-naist-jdic hts-voice-nitech-jp-atr503-m001",
    },
}

--- Where the manual route is written down (docs/LINUX.md, "Japanese voices").
SpeechVoice.MANUAL_URL = "https://github.com/Pugnator/KaiwaLens/blob/develop/docs/LINUX.md#japanese-voices"

--- The manual route's address, for the card.
function SpeechVoice.manualUrl()
    return SpeechVoice.MANUAL_URL
end

--- {id=, version=} from the text of /etc/os-release; missing fields are "".
function SpeechVoice.parseOsRelease(text)
    local out = { id = "", version = "" }
    for line in (text or ""):gmatch("[^\r\n]+") do
        local key, value = line:match("^%s*([%w_]+)%s*=%s*(.-)%s*$")
        if key then
            value = value:gsub('^"(.*)"$', "%1"):gsub("^'(.*)'$", "%1")
            if key == "ID" then
                out.id = value:lower()
            elseif key == "VERSION_ID" then
                out.version = value
            end
        end
    end
    return out
end

--- The packages to install on Linux, as one line, or "" for the manual
--- route. Without speech-dispatcher at all, it comes first.
function SpeechVoice.linuxPackages(osRelease, platformReason)
    local release = SpeechVoice.parseOsRelease(osRelease)
    local byRelease = SpeechVoice.LINUX_PACKAGES[release.id]
    local packages = byRelease and byRelease[release.version]
    if not packages then
        return ""
    end
    if platformReason == "no-speech-service" then
        return "speech-dispatcher " .. packages
    end
    return packages
end

--- The card's status on @p system ("linux", "macos") from the platform's
--- reason: "ready", "missing_linux" (with packages to name),
--- "missing_linux_manual" (a distribution without packages) or
--- "missing_macos".
function SpeechVoice.platformStatus(system, platformReason, osRelease)
    if platformReason == nil or platformReason == "" then
        return "ready"
    end
    if system == "macos" then
        return "missing_macos"
    end
    if SpeechVoice.linuxPackages(osRelease, platformReason) == "" then
        return "missing_linux_manual"
    end
    return "missing_linux"
end

--[[ ── The half that touches the system ─────────────────────────────────

    Everything below goes through SpeechHost, the C++ table. On a build
    without it (a Lua unit test, a non-Windows host) the calls degrade to
    empty lists rather than raising: a missing capability is a status, not
    an error.
]]

local function hostCall(name, ...)
    local host = rawget(_G, "SpeechHost")
    if type(host) ~= "table" or type(host[name]) ~= "function" then
        return nil
    end
    local ok, result = pcall(host[name], ...)
    if not ok then
        print("SpeechVoice: SpeechHost." .. name .. " failed: " .. tostring(result))
        return nil
    end
    return result
end

--- The live status of this PC.
function SpeechVoice.status()
    local sapi = hostCall("sapiVoices") or {}
    local oneCore = hostCall("oneCoreVoices") or {}
    return SpeechVoice.statusFrom(sapi, oneCore)
end

--- Every voice the application can currently speak with, for the log.
function SpeechVoice.describe()
    local sapi = hostCall("sapiVoices") or {}
    local oneCore = hostCall("oneCoreVoices") or {}
    local names = {}
    for _, v in ipairs(sapi) do
        names[#names + 1] = tostring(v.name) .. " [" .. tostring(v.language) .. "]"
    end
    return string.format("SAPI5: %d (%s); OneCore: %d", #sapi, table.concat(names, ", "), #oneCore)
end

--- Do whatever this PC needs, and say what happened, as a token the
--- screen words in the learner's language (spec 024): "ready",
--- "unsupported", "refused", "pending_hidden" or "pending_missing". The
--- caller re-reads status() afterwards to decide whether to keep offering
--- the button - which it will, until a restart, because an elevated
--- installer runs in a process this one cannot watch and the status
--- genuinely has not changed yet.
function SpeechVoice.ensureOutcome()
    local status = SpeechVoice.status()
    if status == "ready" then
        return "ready"
    end

    -- Both actions need administrator rights, so both are a UAC prompt the
    -- user can refuse. Refusal is reported plainly and is not retried.
    local launched
    if status == "hidden" then
        launched = hostCall("exposeOneCoreVoices")
    else
        launched = hostCall("installJapaneseVoice")
    end

    if launched == nil then
        return "unsupported"
    end
    if launched ~= true then
        return "refused"
    end
    return "pending_" .. status
end

--- The English for an outcome: what the log records, and what ensure()
--- returns for callers that want a sentence.
function SpeechVoice.outcomeMessage(outcome)
    if outcome == "ready" then
        return SpeechVoice.message("ready")
    elseif outcome == "unsupported" then
        return "Voice installation is only available on Windows."
    elseif outcome == "refused" then
        return SpeechVoice.refusedMessage()
    elseif outcome == "pending_hidden" then
        return SpeechVoice.pendingMessage("hidden")
    end
    return SpeechVoice.pendingMessage("missing")
end

--- Do whatever this PC needs, and say what happened, in English.
function SpeechVoice.ensure()
    return SpeechVoice.outcomeMessage(SpeechVoice.ensureOutcome())
end

--- The manual route, for a user who would rather not hand us a UAC prompt.
--- Opens the Windows language settings page; needs no elevation.
function SpeechVoice.openSettings()
    return hostCall("openLanguageSettings") == true
end

return SpeechVoice
