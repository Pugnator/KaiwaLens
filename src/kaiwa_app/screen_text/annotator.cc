/// @file annotator.cc
/// @brief Spec 068 research R5.

#include "screen_text/annotator.hh"

#include "flashcard_save.hh"
#include "kaiwa_snippet.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "nihongo/furigana.hh"
#include "nihongo/grammar/constructions.hh"
#include "nihongo/grammar/parts_of_speech.hh"
#include "reading_strip.hh"
#include "ui_text.hh"
#include "watch_words.hh"

#include <exception>

namespace Kaiwa::ScreenText
{

namespace
{

WordKnown knownOf(KaiwaUI::Familiarity f)
{
    switch (f)
    {
    case KaiwaUI::Familiarity::New:
        return WordKnown::New;
    case KaiwaUI::Familiarity::Learning:
        return WordKnown::Learning;
    case KaiwaUI::Familiarity::Known:
        return WordKnown::Known;
    }
    return WordKnown::New;
}

/// The readings of a word as runs of the line: each segment's place counted
/// from the word's first character. A word whose segments do not spell it is
/// left without readings rather than given misplaced ones.
std::vector<RubyRun> rubyOf(const KaiwaUI::Strip::Token &token, const ReadingStyle &style)
{
    std::vector<RubyRun> runs;
    if (token.reading.empty())
    {
        return runs;
    }
    const auto segments =
        Nihongo::readingAnnotations(token.surface, token.dictionaryForm, token.reading, style.mode, style.coverage);
    std::size_t at = token.beginCp;
    std::string spelled;
    for (const Nihongo::FuriganaSegment &segment : segments)
    {
        const std::size_t n = codePointCount(segment.text);
        if (!segment.furigana.empty() && n > 0)
        {
            runs.push_back({at, at + n, segment.furigana});
        }
        at += n;
        spelled += segment.text;
    }
    if (spelled != token.surface || at != token.endCp)
    {
        return {};
    }
    return runs;
}

} // namespace

AnnotatedLine annotate(uint64_t lineId, const std::string &text, const KaiwaUI::FamiliarityRule &rule,
                       const ReadingStyle &style)
{
    RECORD_CALL();
    AnnotatedLine out;
    out.lineId = lineId;
    out.text = text;
    try
    {
        // The strip's words and familiarity, exactly (FR-009, FR-011).
        const KaiwaUI::Strip::Line line =
            KaiwaUI::Strip::buildLine(text, KaiwaUI::Watch::tokenize(text), rule, KaiwaUI::Watch::distinctDaysOf,
                                      KaiwaUI::Flashcards::isSaved, {});
        std::vector<std::vector<std::string>> posTexts(line.tokens.size());
        {
            // The card's part of speech: the entry's JMdict classes (FR-012).
            auto search = SnippetProcessor::get().lockSearch();
            if (search && search->jmdict)
            {
                for (std::size_t i = 0; i < line.tokens.size(); ++i)
                {
                    if (line.tokens[i].entryId != 0)
                    {
                        posTexts[i] = search->jmdict->pos_by_id(line.tokens[i].entryId);
                    }
                }
            }
        }
        for (std::size_t i = 0; i < line.tokens.size(); ++i)
        {
            const KaiwaUI::Strip::Token &token = line.tokens[i];
            WordMark word;
            word.beginCp = token.beginCp;
            word.endCp = token.endCp;
            word.entryId = token.entryId;
            word.known = knownOf(token.familiarity);
            word.ruby = rubyOf(token, style); // FR-008
            if (!posTexts[i].empty())
            {
                const std::string label = Grammar::PartsOfSpeech::compare(posTexts[i], {}).jmdict;
                if (!label.empty())
                {
                    word.partOfSpeech = KaiwaUI::Text::term("grammar.term.", label);
                }
            }
            out.words.push_back(std::move(word));
        }

        // The grammar catalogue's patterns (Lua), as the capture popups find
        // them. One finder, on this lane only: it is not thread-safe.
        static Grammar::ConstructionFinder finder;
        for (const Grammar::ConstructionMatch &match : finder.find(text))
        {
            out.patterns.push_back({match.from, match.to, match.id, match.name});
        }
    }
    catch (const std::exception &e)
    {
        LOG_WARN("[lens] a line could not be annotated: {}\n", e.what());
        out.words.clear();
        out.patterns.clear();
    }
    return out;
}

} // namespace Kaiwa::ScreenText
