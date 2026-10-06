/**
 * @file speech_wrapper.cc
 * @brief The platform half of the Japanese-voice helper (spec 022, US5).
 *
 * Lua owns the policy - what the three states mean, what the user is told,
 * which action follows - because that is text and rules, and it is unit
 * tested without a registry. This file owns only what Lua cannot do: read
 * Windows' two voice hives, and ask Windows to change something.
 *
 * Why the registry rather than SAPI's own enumeration: the whole point is to
 * see the voices SAPI CANNOT. Windows keeps two stores, `Speech\Voices`
 * (SAPI5, what KaiwaLens speaks through) and `Speech_OneCore\Voices`, and
 * they hold different sets - measured on the development machine, OneCore
 * had Mark and Pavel where SAPI5 had neither. Enumerating through SAPI would
 * report "no Japanese voice" for a PC that has one installed and merely out
 * of reach, and send the user to download something they already own.
 *
 * Nothing here is silent. Both changes need administrator rights - so does
 * merely LISTING capabilities, which is why this cannot pre-check what it is
 * about to install - so both go through a UAC prompt the user can refuse.
 */
#include <cstdint>
#include <lua.hpp>
#include <luabind/lua_bind.hh>
#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace LuaScripting
{
namespace
{

struct VoiceRow
{
    std::string name;
    std::string language; ///< ISO code ("ja") where Windows can resolve it.
};

#ifdef _WIN32
std::string narrow(const std::wstring &wide)
{
    if (wide.empty())
    {
        return {};
    }
    const int32_t need =
        WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int32_t>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int32_t>(wide.size()), out.data(), need, nullptr,
                        nullptr);
    return out;
}

std::wstring readValue(HKEY key, const wchar_t *name)
{
    DWORD type = 0;
    DWORD bytes = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS || bytes == 0)
    {
        return {};
    }
    std::wstring out(bytes / sizeof(wchar_t) + 1, L'\0');
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(out.data()), &bytes) != ERROR_SUCCESS)
    {
        return {};
    }
    out.resize(wcslen(out.c_str()));
    return out;
}

/// The registry records a voice's language as a hex LCID list ("411" is
/// Japanese). Resolve to the ISO name the policy matches on; when Windows
/// cannot resolve it, hand the raw value over rather than dropping the
/// voice - the Lua side accepts both.
std::string languageOf(const std::wstring &lcidHexList)
{
    if (lcidHexList.empty())
    {
        return {};
    }
    const std::wstring first = lcidHexList.substr(0, lcidHexList.find(L';'));
    uint32_t lcid = 0;
    try
    {
        lcid = static_cast<uint32_t>(std::stoul(first, nullptr, 16));
    }
    catch (...)
    {
        return narrow(first);
    }
    wchar_t iso[16] = {};
    if (GetLocaleInfoW(static_cast<LCID>(lcid), LOCALE_SISO639LANGNAME, iso, 16) > 0)
    {
        return narrow(iso);
    }
    return narrow(first);
}

std::vector<VoiceRow> voicesUnder(const wchar_t *subKey)
{
    std::vector<VoiceRow> out;
    HKEY tokens = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey, 0, KEY_READ, &tokens) != ERROR_SUCCESS)
    {
        return out; // the hive is absent on this Windows; not an error
    }

    for (DWORD index = 0;; ++index)
    {
        wchar_t name[256] = {};
        DWORD length = 256;
        if (RegEnumKeyExW(tokens, index, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
        {
            break;
        }
        HKEY token = nullptr;
        if (RegOpenKeyExW(tokens, name, 0, KEY_READ, &token) != ERROR_SUCCESS)
        {
            continue;
        }
        VoiceRow row;
        row.name = narrow(readValue(token, nullptr)); // the token's default value is its display name
        if (row.name.empty())
        {
            row.name = narrow(name);
        }
        HKEY attributes = nullptr;
        if (RegOpenKeyExW(token, L"Attributes", 0, KEY_READ, &attributes) == ERROR_SUCCESS)
        {
            row.language = languageOf(readValue(attributes, L"Language"));
            RegCloseKey(attributes);
        }
        RegCloseKey(token);
        out.push_back(std::move(row));
    }
    RegCloseKey(tokens);
    return out;
}

/// Run @p powershell elevated. Returns false when the user dismissed the
/// administrator prompt, which is a decision and not a failure to report as
/// one.
bool runElevated(const std::wstring &powershell)
{
    const std::wstring args = L"-NoProfile -ExecutionPolicy Bypass -Command \"" + powershell + L"\"";
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC;
    info.lpVerb = L"runas"; // the UAC prompt
    info.lpFile = L"powershell.exe";
    info.lpParameters = args.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info) == FALSE)
    {
        const DWORD err = GetLastError();
        // ERROR_CANCELLED is the user saying no. Anything else is worth a log
        // line, because it is the case we did not anticipate.
        if (err != ERROR_CANCELLED)
        {
            LOG_INFO("Speech: elevated launch failed, error {}\n", err);
        }
        return false;
    }
    return true;
}
#endif // _WIN32

void pushVoices(lua_State *L, const std::vector<VoiceRow> &rows)
{
    lua_createtable(L, static_cast<int32_t>(rows.size()), 0);
    int32_t index = 1;
    for (const auto &row : rows)
    {
        lua_createtable(L, 0, 2);
        lua_pushlstring(L, row.name.c_str(), row.name.size());
        lua_setfield(L, -2, "name");
        lua_pushlstring(L, row.language.c_str(), row.language.size());
        lua_setfield(L, -2, "language");
        lua_rawseti(L, -2, index++);
    }
}

int32_t Speech_sapiVoices(lua_State *L)
{
    RECORD_CALL();
#ifdef _WIN32
    pushVoices(L, voicesUnder(L"SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens"));
#else
    pushVoices(L, {});
#endif
    return 1;
}

int32_t Speech_oneCoreVoices(lua_State *L)
{
    RECORD_CALL();
#ifdef _WIN32
    pushVoices(L, voicesUnder(L"SOFTWARE\\Microsoft\\Speech_OneCore\\Voices\\Tokens"));
#else
    pushVoices(L, {});
#endif
    return 1;
}

int32_t Speech_installJapaneseVoice(lua_State *L)
{
    RECORD_CALL();
#ifdef _WIN32
    // Capability names carry a version suffix that differs between Windows
    // builds, so match by prefix rather than pinning a string that will rot.
    // Basic comes first because the text-to-speech component depends on it.
    // Listing capabilities itself needs elevation, which is why this whole
    // command runs inside the elevated process rather than pre-checking here.
    //
    // The mirror at the end is not optional: a freshly installed voice lands
    // in the OneCore store, and KaiwaLens speaks through SAPI5.
    static const wchar_t *kScript =
        L"$ErrorActionPreference='Stop';"
        L"foreach ($p in @('Language.Basic~~~ja-JP','Language.TextToSpeech~~~ja-JP','Language.Speech~~~ja-JP')) {"
        L"  $c = Get-WindowsCapability -Online | Where-Object { $_.Name -like ($p + '*') } | Select-Object -First 1;"
        L"  if ($c -and $c.State -ne 'Installed') { Write-Host ('Installing ' + $c.Name); "
        L"    Add-WindowsCapability -Online -Name $c.Name | Out-Null } };"
        L"$src='HKLM:\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices\\Tokens';"
        L"$dst='HKLM:\\SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens';"
        L"Get-ChildItem $src -ErrorAction SilentlyContinue | ForEach-Object {"
        L"  $lang = (Get-ItemProperty (Join-Path $_.PSPath 'Attributes') -ErrorAction SilentlyContinue).Language;"
        L"  if ($lang -like '411*') { Copy-Item $_.PSPath (Join-Path $dst $_.PSChildName) -Recurse -Force "
        L"    -ErrorAction SilentlyContinue } };"
        L"Write-Host 'Done. Restart KaiwaLens to use the voice.'; Start-Sleep -Seconds 4";
    lua_pushboolean(L, runElevated(kScript) ? 1 : 0);
#else
    lua_pushnil(L);
#endif
    return 1;
}

int32_t Speech_exposeOneCoreVoices(lua_State *L)
{
    RECORD_CALL();
#ifdef _WIN32
    // The voice is already downloaded; it is only in the store SAPI5 does
    // not read. Copy the Japanese tokens across and change nothing else.
    static const wchar_t *kScript =
        L"$src='HKLM:\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices\\Tokens';"
        L"$dst='HKLM:\\SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens';"
        L"$n=0; Get-ChildItem $src | ForEach-Object {"
        L"  $lang = (Get-ItemProperty (Join-Path $_.PSPath 'Attributes') -ErrorAction SilentlyContinue).Language;"
        L"  if ($lang -like '411*') { Copy-Item $_.PSPath (Join-Path $dst $_.PSChildName) -Recurse -Force; $n++ } };"
        L"Write-Host ('Voices made visible: ' + $n + '. Restart KaiwaLens.'); Start-Sleep -Seconds 4";
    lua_pushboolean(L, runElevated(kScript) ? 1 : 0);
#else
    lua_pushnil(L);
#endif
    return 1;
}

int32_t Speech_openLanguageSettings(lua_State *L)
{
    RECORD_CALL();
#ifdef _WIN32
    const auto result = ShellExecuteW(nullptr, L"open", L"ms-settings:regionlanguage", nullptr, nullptr, SW_SHOWNORMAL);
    lua_pushboolean(L, reinterpret_cast<INT_PTR>(result) > 32 ? 1 : 0);
#else
    lua_pushnil(L);
#endif
    return 1;
}

} // namespace

void registerSpeechHost(lua_State *L)
{
    static const luaL_Reg speechLib[] = {{"sapiVoices", Speech_sapiVoices},
                                         {"oneCoreVoices", Speech_oneCoreVoices},
                                         {"installJapaneseVoice", Speech_installJapaneseVoice},
                                         {"exposeOneCoreVoices", Speech_exposeOneCoreVoices},
                                         {"openLanguageSettings", Speech_openLanguageSettings},
                                         {nullptr, nullptr}};

    luaL_newlib(L, speechLib);
    lua_setglobal(L, "SpeechHost");
}

} // namespace LuaScripting
