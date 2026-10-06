/**
 * @file sense_tags.cc
 * @brief The tag table. See sense_tags.hh and docs/SENSE-FILTERING.md.
 */
#include "nihongo/sense_tags.hh"

#include "logger/log.hpp"
#include "settings/manager.hh"

#include <cstdint>
#include <algorithm>
#include <array>
#include <unordered_map>

namespace Nihongo::SenseTags
{
namespace
{
constexpr std::array<std::string_view, static_cast<std::size_t>(Group::Count)> kNames = {
    "offensive", "slang",     "colloquial", "obsolete", "rare",     "dialect",
    "names",     "honorific", "formal",     "jocular",  "gendered", "childish",
};

/// JMdict's expanded MISC text -> group. Every value present in the shipped
/// corpus is listed, including the ones that map to nothing: an unlisted tag
/// is indistinguishable from a tag nobody has classified yet, and the
/// difference matters when JMdict adds one.
const std::unordered_map<std::string_view, Group> &tagTable()
{
    static const std::unordered_map<std::string_view, Group> kTable = {
        // ── offensive ──
        {"vulgar expression or word", Group::Offensive},
        {"derogatory", Group::Offensive},
        {"sensitive", Group::Offensive},
        // ── slang ──
        {"slang", Group::Slang},
        {"Internet slang", Group::Slang},
        {"manga slang", Group::Slang},
        // ── colloquial ──
        {"colloquial", Group::Colloquial},
        {"familiar language", Group::Colloquial},
        // ── obsolete ──
        {"archaic", Group::Obsolete},
        {"obsolete term", Group::Obsolete},
        {"dated term", Group::Obsolete},
        {"historical term", Group::Obsolete},
        // ── rare ──
        {"rare term", Group::Rare},
        // ── names ──
        {"organization name", Group::Names},
        {"work of art, literature, music, etc. name", Group::Names},
        {"company name", Group::Names},
        {"product name", Group::Names},
        {"service", Group::Names},
        {"character", Group::Names},
        {"family or surname", Group::Names},
        {"place name", Group::Names},
        {"event", Group::Names},
        {"full name of a particular person", Group::Names},
        {"fiction", Group::Names},
        {"quotation", Group::Names},
        {"deity", Group::Names},
        {"mythology", Group::Names},
        {"legend", Group::Names},
        {"given name or forename, gender not specified", Group::Names},
        {"object", Group::Names},
        {"unclassified name", Group::Names},
        {"ship name", Group::Names},
        {"document", Group::Names},
        {"creature", Group::Names},
        {"religion", Group::Names},
        {"group", Group::Names},
        // ── style: shown by default, hideable ──
        {"honorific or respectful (sonkeigo) language", Group::Honorific},
        {"polite (teineigo) language", Group::Honorific},
        {"humble (kenjougo) language", Group::Honorific},
        {"formal or literary term", Group::Formal},
        {"poetical term", Group::Formal},
        {"jocular, humorous term", Group::Jocular},
        {"euphemistic", Group::Jocular},
        {"female term or language", Group::Gendered},
        {"male term or language", Group::Gendered},
        {"children's language", Group::Childish},
        // ── deliberately ungrouped ──
        // How a word is written or built, not who should read it. Hiding
        // these would delete ordinary vocabulary: 11,771 senses are "usually
        // written using kana alone" alone.
        {"word usually written using kana alone", Group::Count},
        {"abbreviation", Group::Count},
        {"onomatopoeic or mimetic word", Group::Count},
        {"yojijukugo", Group::Count},
        {"idiomatic expression", Group::Count},
        {"proverb", Group::Count},
    };
    return kTable;
}
} // namespace

std::string_view nameOf(Group group)
{
    const auto index = static_cast<std::size_t>(group);
    return index < kNames.size() ? kNames[index] : std::string_view{};
}

Group groupFromName(std::string_view name)
{
    for (std::size_t i = 0; i < kNames.size(); ++i)
    {
        if (kNames[i] == name)
        {
            return static_cast<Group>(i);
        }
    }
    return Group::Count;
}

Group groupOfMiscTag(std::string_view miscText)
{
    const auto &table = tagTable();
    const auto it = table.find(miscText);
    return it == table.end() ? Group::Count : it->second;
}

std::vector<Group> defaultHidden()
{
    return {Group::Offensive, Group::Slang,   Group::Colloquial, Group::Obsolete,
            Group::Rare,      Group::Dialect, Group::Names};
}

void Mask::add(Group group)
{
    if (group != Group::Count)
    {
        bits |= (1U << static_cast<uint32_t>(group));
    }
}

bool Mask::has(Group group) const
{
    return group != Group::Count && (bits & (1U << static_cast<uint32_t>(group))) != 0;
}

bool Mask::hidesMiscTag(std::string_view miscText) const
{
    return has(groupOfMiscTag(miscText));
}

Mask configuredMask()
{
    Mask mask;
    const auto names = Settings::SettingsManager::get().getStringList("dictionary.senses.hide");
    if (names.empty())
    {
        for (const auto group : defaultHidden())
        {
            mask.add(group);
        }
        return mask;
    }

    for (const auto &name : names)
    {
        const Group group = groupFromName(name);
        if (group == Group::Count)
        {
            // Logged, not ignored. A typo here shows the senses it was
            // written to suppress, and silence would make that look like the
            // filter simply not working.
            LOG_INFO("SenseTags: unknown group '{}' in dictionary.senses.hide - ignored\n", name);
            continue;
        }
        mask.add(group);
    }
    return mask;
}

} // namespace Nihongo::SenseTags
