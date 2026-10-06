/**
 * @file sense_tags.hh
 * @brief Which senses a learner is shown, in a learner's vocabulary.
 *
 * JMdict tags a sense with the lexicographer's terms: `vulg`, `sl`, `net-sl`,
 * `arch`, `obs`, `ksb`. Those are the right words for the dictionary and the
 * wrong ones for a settings screen, so the configuration names GROUPS -
 * "offensive", "slang", "obsolete" - and this file is the single table that
 * maps one onto the other. See docs/SENSE-FILTERING.md for the full inventory
 * and the policy behind the defaults.
 *
 * The problem being solved is not tidiness. 猫 sense 6, 息子's slang sense and
 * あれ's are all correct lexicography, and all of them reached the screen of
 * somebody studying vocabulary. Until `sense_no` existed the only available
 * filter was to drop the entire word - 猫 together with "cat" - which is why
 * this arrives with the corpus change rather than before it.
 */
#pragma once

#include "kaiwa_api.hh"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Nihongo::SenseTags
{

/// A learner-facing category. The settings file spells these, not JMdict's.
enum class Group
{
    Offensive,  ///< vulgar, derogatory, sensitive
    Slang,      ///< slang, Internet slang, manga slang
    Colloquial, ///< colloquial, familiar
    Obsolete,   ///< archaic, obsolete, dated, historical
    Rare,       ///< rare term
    Dialect,    ///< any SenseElement.dial value
    Names,      ///< organisation, product, person, place, work of art, ...
    Honorific,  ///< sonkeigo, teineigo, kenjougo
    Formal,     ///< formal or literary, poetical
    Jocular,    ///< jocular, euphemistic
    Gendered,   ///< female term, male term
    Childish,   ///< children's language
    Count
};

/// The name used in basic_settings.yml, e.g. "offensive".
KAIWA_API std::string_view nameOf(Group group);

/// Parse a settings name. Unknown names return Count, which the caller should
/// report rather than ignore: a typo in the hide list would otherwise show the
/// very senses it was written to suppress, silently.
KAIWA_API Group groupFromName(std::string_view name);

/**
 * @brief The group a JMdict MISC value belongs to, or Count for none.
 *
 * Takes the EXPANDED entity text as the corpus stores it - "vulgar expression
 * or word", not "vulg" - because that is what the XML entities resolve to on
 * import and what a query returns.
 *
 * Tags describing how a word is written or built rather than who should see
 * it - "word usually written using kana alone", "abbreviation", "proverb" -
 * belong to no group on purpose. They are not a register, and hiding them
 * would remove ordinary vocabulary.
 */
KAIWA_API Group groupOfMiscTag(std::string_view miscText);

/// Every group hidden unless the settings say otherwise. Register, currency,
/// region and proper nouns; the style groups stay visible because a learner
/// needs keigo and set phrases.
KAIWA_API std::vector<Group> defaultHidden();

/// The configured hide list as a bitmask over Group, one bit per group.
/// Built once and passed down, since it is consulted per gloss row.
struct KAIWA_API Mask
{
    uint32_t bits = 0;

    void add(Group group);
    [[nodiscard]] bool has(Group group) const;
    [[nodiscard]] bool empty() const
    {
        return bits == 0;
    }

    /// Whether a sense carrying `miscText` should be hidden.
    [[nodiscard]] bool hidesMiscTag(std::string_view miscText) const;
};

/// Read `dictionary.senses.hide` from settings, falling back to
/// defaultHidden() when the key is absent. An unknown name is logged and
/// skipped.
KAIWA_API Mask configuredMask();

} // namespace Nihongo::SenseTags
