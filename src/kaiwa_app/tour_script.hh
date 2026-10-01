/**
 * @file tour_script.hh
 * @brief The settings a tour caption may name (spec 023 FR-007, spec 031
 *        FR-010). Pure data: no window, no settings.
 *
 * Captions never write a shortcut: they say `{key:hotkeys.capture}` and the
 * tour fills in the binding the learner actually has. The chapters
 * themselves are tour/tour_chapters.cc's.
 */

#pragma once

#include <string_view>
#include <vector>

namespace Tour
{

/// Every setting a `{key:...}` placeholder may name, with the default a
/// caption falls back to when the setting is missing.
struct KnownKey
{
    std::string_view setting;
    std::string_view fallback;
};
const std::vector<KnownKey> &knownKeys();

} // namespace Tour
