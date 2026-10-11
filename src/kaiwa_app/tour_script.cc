/**
 * @file tour_script.cc
 * @brief The settings a tour caption may name. See the header.
 */

#include "tour_script.hh"

namespace Tour
{

const std::vector<KnownKey> &knownKeys()
{
    // The fallbacks are basic_settings.yml's defaults, used only if a
    // settings file has lost the key altogether.
    static const std::vector<KnownKey> keys = {
        {"hotkeys.capture", "Ctrl+Alt+X"},
        {"hotkeys.dictionary", "Ctrl+Alt+D"},
        {"hotkeys.watch_screenshot", "Ctrl+Alt+S"},
        {"hotkeys.grammar", "Ctrl+Alt+G"},
        {"hotkeys.watch", "Ctrl+Alt+W"},
    };
    return keys;
}

} // namespace Tour
