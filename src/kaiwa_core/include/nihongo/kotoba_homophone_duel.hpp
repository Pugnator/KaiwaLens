/**
 * @file kotoba_homophone_duel.hpp
 * @brief Homophone Duel round generation (spec 021, US1).
 *
 * The learner sees a reading and a gloss and picks the word actually written
 * that way among words that SOUND identical: なく → 泣く / 鳴く, きゅう → 急
 * / 球 / 給 / 旧 / 九. This is the confusable a native speaker also has to
 * resolve, so the wrong answers are plausible by construction — nothing is
 * scored or invented; the rivals are simply the other members of the group.
 *
 * Pure half, in the Kanji Duel mould: plain data in, a Round out,
 * deterministic under a seed, no database and no UI. The engine builds the
 * groups from the corpus (research R1: a reading shared by two or more
 * distinct entries that each have a kanji written form) and owns the round
 * lifecycle; the window only draws.
 *
 * FAIRNESS, non-negotiable: a rival may never carry the prompted gloss. A
 * group whose members all share a gloss cannot deal that gloss; the generator
 * tries another gloss, another target, another group, and returns nullopt
 * rather than pad with an unrelated word (spec US1 scenario 4).
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba::HomophoneDuel
{
/// One word of a group, with everything a round needs to know.
struct Member
{
    uint32_t entryId = 0;
    std::string surface;              ///< The kanji written form shown as a choice.
    std::string reading;              ///< The shared reading (kept per member for the log).
    std::vector<std::string> glosses; ///< English, sense order.
    int level = 0;                    ///< JLPT 1–5; 0 when unlisted.
    uint32_t commonness = 0;          ///< priority_score_by_id.
    bool targetEligible = true;       ///< Curriculum scoping may narrow answers.
};

struct Group
{
    std::string reading;
    std::vector<Member> members; ///< Two or more distinct entries.
};

struct Choice
{
    uint32_t entryId = 0;
    std::string surface;
    std::string reading;
    std::string gloss; ///< The member's own first gloss — for the result screen.
};

struct Round
{
    std::string reading;
    std::string gloss;           ///< The prompt: what the right word means.
    std::vector<Choice> choices; ///< Shuffled; the target appears exactly once. 2–4 entries.
    int correctIndex = -1;       ///< Engine-side only. Never serialised.
    uint32_t seed = 0;
    uint32_t targetEntryId = 0;
};

/// How far from the learner's level a rival may come. Easy: at or below the
/// learner's level (higher N number). Normal: within one level. Hard: any
/// listed or unlisted word. [H] — set from tools/word_relationships_sim.py.
enum class Band
{
    Easy,
    Normal,
    Hard
};

/// True when `m` carries `gloss` (case-insensitive exact match on any sense).
/// Such a member may be the target but never a rival for that gloss.
bool satisfiesPrompt(const Member &m, const std::string &gloss);

/**
 * Build one round from `pool`, deterministically under `seed`.
 *
 * `learnerLevel` is the JLPT number (5 = N5). Rules, in order:
 *  - Pick a group with at least two members inside the band's level window.
 *  - Pick a target member and a gloss no other member carries; failing that,
 *    next gloss, then next target, then next group. Eight attempts, then
 *    nullopt.
 *  - Rivals are the other members in the window, ranked by level proximity
 *    to the learner then by commonness, capped at three.
 *  - Shuffle; set correctIndex.
 */
std::optional<Round> generateRound(const std::vector<Group> &pool, uint32_t seed, Band band, int learnerLevel);
} // namespace Kotoba::HomophoneDuel
