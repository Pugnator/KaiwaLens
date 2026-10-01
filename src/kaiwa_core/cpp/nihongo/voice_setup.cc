/**
 * @file voice_setup.cc
 * @brief Forwarding to the SpeechVoice Lua module (spec 022, US5).
 *
 * Nothing here decides anything. The three states, their wording and the
 * action that follows each live in `src/kaiwa_core/lua/speech/voice.lua`,
 * where the pure half is unit tested without a registry.
 */
#include "nihongo/voice_setup.hh"

#include <luabind/lua_facade.hh>
#include "logger/log.hpp"

namespace Kaiwa::Speech
{
namespace
{
/// One facade for the module. Lazily built: a shell that never opens a word
/// card never pays for the Lua state.
LuaScripting::LuaTableFacade &facade()
{
    static LuaScripting::LuaTableFacade instance("SpeechVoice"); // NOSONAR — lazy by design
    return instance;
}
} // namespace

VoiceSetup japaneseVoiceSetup()
{
    VoiceSetup out;
    try
    {
        out.status = facade().callFunction<std::string>("status");
        out.message = facade().callFunction<std::string>("message", out.status);
        out.actionLabel = facade().callFunction<std::string>("actionLabel", out.status);
    }
    catch (const std::exception &e)
    {
        // A broken helper must not take the card down with it. Report the
        // state honestly instead: no voice, and no offer we cannot honour.
        LOG_INFO("Speech: voice setup query failed: {}\n", e.what());
        out.status = "unknown";
        out.message = "Could not check this PC for a Japanese voice.";
        out.actionLabel.clear();
    }
    return out;
}

VoiceSetup platformVoiceSetup(const std::string &system, const std::string &platformReason,
                              const std::string &osRelease)
{
    VoiceSetup out;
    try
    {
        out.status = facade().callFunction<std::string>("platformStatus", system, platformReason, osRelease);
        if (out.status == "missing_linux")
        {
            out.guidance = facade().callFunction<std::string>("linuxPackages", osRelease, platformReason);
        }
        else if (out.status == "missing_linux_manual")
        {
            out.guidance = facade().callFunction<std::string>("manualUrl");
        }
        out.message = "voice status " + out.status + (out.guidance.empty() ? "" : ": " + out.guidance);
    }
    catch (const std::exception &e)
    {
        LOG_INFO("Speech: voice setup query failed: {}\n", e.what());
        out.status = "unknown";
        out.message = "Could not check this computer for a Japanese voice.";
    }
    return out;
}

std::string runJapaneseVoiceSetup()
{
    try
    {
        LOG_INFO("Speech: voice setup requested; {}\n", describeVoices());
        const std::string outcome = facade().callFunction<std::string>("ensureOutcome");
        LOG_INFO("Speech: voice setup: {} ({})\n", outcome,
                 facade().callFunction<std::string>("outcomeMessage", outcome));
        return outcome;
    }
    catch (const std::exception &e)
    {
        LOG_INFO("Speech: voice setup failed: {}\n", e.what());
        return "failed";
    }
}

bool openLanguageSettings()
{
    try
    {
        return facade().callFunction<bool>("openSettings");
    }
    catch (const std::exception &e)
    {
        LOG_INFO("Speech: opening language settings failed: {}\n", e.what());
        return false;
    }
}

std::string describeVoices()
{
    try
    {
        return facade().callFunction<std::string>("describe");
    }
    catch (const std::exception &)
    {
        return "voice inventory unavailable";
    }
}

} // namespace Kaiwa::Speech
