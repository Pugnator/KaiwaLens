/**
 * @file word_card_model.cc
 * @brief Span arithmetic for the word card header (#338).
 */

#include "word_card_model.hpp"

#include "nihongo/furigana.hpp"
#include "nihongo/unicode_convert.hpp"
#include "ui_text.hpp"
#include "metrics/profiler.hpp"

#include <algorithm>

namespace ui = KaiwaUI::Text;

namespace KaiwaUI
{
namespace
{
/// Shorten a construction's display name to what fits under a bracket:
/// "～なければならない (obligation)" → "obligation". The pattern is already
/// drawn ON the word; repeating it in the label says nothing twice.
std::string bracketLabel(const Grammar::ConstructionMatch &match)
{
    const auto open = match.name.rfind('(');
    const auto close = match.name.rfind(')');
    if (open != std::string::npos && close != std::string::npos && close > open + 1)
    {
        return match.name.substr(open + 1, close - open - 1);
    }
    return !match.id.empty() ? match.id : match.name;
}
} // namespace

std::vector<uint32_t> cardKanji(const std::string &lookedUp, const std::string &shownSpelling)
{
    // Kanji only: the unified block, extension A, the compatibility block
    // and the planes above. "Anything from U+4E00 up" also took in
    // full-width punctuation and half-width katakana.
    const auto isKanji = [](char32_t cp)
    {
        return (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0xF900 && cp <= 0xFAFF) ||
               (cp >= 0x20000 && cp <= 0x3FFFF);
    };
    std::vector<uint32_t> out;
    const auto collect = [&](const std::string &text)
    {
        for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(text))
        {
            if (isKanji(cp) && std::find(out.begin(), out.end(), static_cast<uint32_t>(cp)) == out.end())
            {
                out.push_back(static_cast<uint32_t>(cp));
            }
        }
    };
    collect(lookedUp);
    if (out.empty())
    {
        collect(shownSpelling);
    }
    return out;
}

std::size_t cardCodepointCount(const std::string &utf8)
{
    return UnicodeConvert::detail::utf8ToUtf32(utf8).size();
}

std::string cardUtf8Prefix(const std::string &utf8, std::size_t codepoints)
{
    const auto u32 = UnicodeConvert::detail::utf8ToUtf32(utf8);
    if (codepoints >= u32.size())
    {
        return utf8;
    }
    return UnicodeConvert::toUTF8(u32.substr(0, codepoints));
}

WordCardModel buildWordCardModel(const std::string &scannedSurface, const std::string &dictionaryForm,
                                 const std::string &dictionaryReading, const std::string &gloss,
                                 const std::vector<Grammar::ConstructionMatch> &matches,
                                 const std::string &inflectionLabel)
{
    WordCardModel model;
    model.surface = scannedSurface;
    model.dictionaryForm = dictionaryForm;
    model.gloss = gloss;
    model.dictionaryReading = dictionaryReading;

    const auto surface32 = UnicodeConvert::detail::utf8ToUtf32(scannedSurface);
    const auto dict32 = UnicodeConvert::detail::utf8ToUtf32(dictionaryForm);

    // ── Inflected reading ────────────────────────────────────────────────
    // Map the dictionary reading onto the scanned surface with the same
    // alignment the ruby uses (#289 §3): every segment contributes its
    // furigana where it has one (kanji), its own text where it does not
    // (kana). 食べません + 食べる/たべる → た + べません = たべません.
    if (!dictionaryReading.empty())
    {
        const auto segments = Nihongo::distributeFuriganaForDisplay(scannedSurface, dictionaryForm, dictionaryReading);
        std::string reading;
        for (const auto &seg : segments)
        {
            reading += seg.furigana.empty() ? seg.text : seg.furigana;
        }
        // A reading is kana by definition. When alignment declined, a kanji
        // surface leaks into the join (飲みます stays 飲みます); accepting
        // that would print kanji as the "reading". One rule covers every
        // decline path: kana-only join is a reading, anything else falls
        // back to the dictionary form's.
        const auto isKana = [](char32_t cp)
        { return (cp >= 0x3040 && cp <= 0x309F) || (cp >= 0x30A0 && cp <= 0x30FF) || cp == U'ー'; };
        bool kanaOnly = !reading.empty();
        for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(reading))
        {
            kanaOnly = kanaOnly && isKana(cp);
        }
        model.inflectedReading = kanaOnly ? reading : dictionaryReading;
    }

    // ── Stem span (over-bracket) ─────────────────────────────────────────
    // The prefix shared with the dictionary form: what survives inflection.
    // Only drawn when the word actually inflects — bracketing all of 食べる
    // when 食べる was scanned annotates nothing.
    if (!dict32.empty() && surface32 != dict32)
    {
        std::size_t shared = 0;
        while (shared < surface32.size() && shared < dict32.size() && surface32[shared] == dict32[shared])
        {
            ++shared;
        }
        if (shared > 0)
        {
            model.stem = CardSpan{0, shared, {}};
        }
    }

    // ── Construction spans (under-brackets) ──────────────────────────────
    for (const auto &match : matches)
    {
        CardSpan span;
        span.from = (std::min)(match.from, surface32.size());
        span.to = (std::min)(match.to, surface32.size());
        if (span.from >= span.to)
        {
            continue; // clipped away or empty — nothing to bracket
        }
        span.label = bracketLabel(match);
        span.fullName = match.name;
        span.meaning = match.meaning;
        model.constructions.push_back(std::move(span));
    }

    // ── Inflection span ──────────────────────────────────────────────────
    // ません is not a "construction" — the catalogue names multi-morpheme
    // patterns; plain inflection belongs to the deinflection engine. When the
    // word is inflected and no construction already brackets the tail, the
    // analyzer's own words (polite negative) bracket it instead.
    if (!inflectionLabel.empty() && model.stem.to > 0 && model.stem.to < surface32.size())
    {
        const bool tailCovered = std::any_of(model.constructions.begin(), model.constructions.end(),
                                             [&](const CardSpan &s) { return s.to > model.stem.to; });
        if (!tailCovered)
        {
            model.constructions.push_back(CardSpan{model.stem.to, surface32.size(), inflectionLabel});
        }
    }

    return model;
}

std::vector<CardAction> cardActions(const CardActionInputs &in)
{
    const auto action = [](CardAction::Kind kind, bool available, const char *reason)
    { return CardAction{kind, available, available ? std::string() : std::string(reason), {}}; };
    const bool hasEntry = in.entryId != 0;
    return {
        action(CardAction::Kind::Save, hasEntry, ui::key("card.action.save.no_entry")),
        action(CardAction::Kind::Grammar, in.constructionCount > 0, ui::key("card.action.grammar.none")),
        action(CardAction::Kind::Relationships, hasEntry, ui::key("card.action.relations.no_entry")),
        action(CardAction::Kind::Hear, in.japaneseVoice, ui::key("card.voice.missing")),
    };
}

RelationshipsView relationshipsView(const WordRelationships &relations, std::size_t perSection)
{
    RelationshipsView view;
    const auto add = [&](const char *labelKey, const std::vector<RelatedWord> &words)
    {
        RelationshipSection section{labelKey, {}};
        for (const auto &word : words)
        {
            if (section.words.size() >= perSection)
            {
                break;
            }
            const auto sameSpelling = [&word](const RelatedWord &seen) { return seen.word == word.word; };
            if (!word.word.empty() && std::none_of(section.words.begin(), section.words.end(), sameSpelling))
            {
                section.words.push_back(word);
            }
        }
        if (!section.words.empty())
        {
            view.sections.push_back(std::move(section));
        }
    };
    add(ui::key("card.relations.sounds_like"), relations.soundsLike);
    add(ui::key("card.relations.opposite"), relations.opposite);
    add(ui::key("card.relations.family"), relations.family);
    if (view.sections.empty())
    {
        view.statementKey = ui::key("card.relations.none");
    }
    return view;
}

std::vector<std::vector<Nihongo::FuriganaSegment>> cardReadingLines(const std::string &scannedSurface,
                                                                    const std::string &dictionaryForm,
                                                                    const std::vector<std::string> &readings)
{
    RECORD_CALL();
    std::vector<std::vector<Nihongo::FuriganaSegment>> lines;
    for (const auto &reading : readings)
    {
        auto line = Nihongo::distributeFuriganaForDisplay(scannedSurface, dictionaryForm, reading);
        if (line.empty() || std::find(lines.begin(), lines.end(), line) != lines.end())
        {
            continue;
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

} // namespace KaiwaUI
