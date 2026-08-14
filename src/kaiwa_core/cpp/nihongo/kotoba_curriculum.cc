/**
 * @file kotoba_curriculum.cc
 * @brief Curriculum pack parsing (#353).
 */

#include "nihongo/kotoba_curriculum.hpp"
#include "logger/log.hpp"

#include "yaml-cpp/yaml.h"

#define INCBIN_PREFIX kaiwa_
#include "incbin.h"

// Paths resolve against the build dir; the Dictionaries target copies the
// packs there (dicts/CMakeLists.txt), same arrangement as the JLPT CSVs.
INCBIN(CurriculumKanjiN5, "dicts/curriculum/kanji_n5.yml");
INCBIN(CurriculumKanjiN4, "dicts/curriculum/kanji_n4.yml");
INCBIN(CurriculumVocabN4, "dicts/curriculum/vocab_n4.yml");
INCBIN(CurriculumGrammarShokyu2, "dicts/curriculum/grammar_shokyu2.yml");

namespace Kotoba::Curriculum
{
namespace
{

std::vector<std::string> stringList(const YAML::Node &node)
{
    std::vector<std::string> out;
    if (node && node.IsSequence())
    {
        for (const auto &v : node)
        {
            out.push_back(v.as<std::string>());
        }
    }
    return out;
}

KanjiPack parseKanjiPack(const unsigned char *data, unsigned int size, const char *name)
{
    KanjiPack pack;
    try
    {
        const YAML::Node root = YAML::Load(std::string(reinterpret_cast<const char *>(data), size));
        pack.source = root["source"] ? root["source"].as<std::string>() : "";
        pack.level = root["level"] ? root["level"].as<std::string>() : "";
        for (const auto &item : root["items"])
        {
            KanjiEntry e;
            e.literal = item["kanji"].as<std::string>();
            e.lesson = item["lesson"] ? item["lesson"].as<int>() : 0;
            e.seq = item["seq"] ? item["seq"].as<int>() : 0;
            e.strokes = item["strokes"] ? item["strokes"].as<int>() : 0;
            e.kun = stringList(item["kun"]);
            e.on = stringList(item["on"]);
            e.meanings = stringList(item["meanings"]);
            pack.maxLesson = (std::max)(pack.maxLesson, e.lesson);
            pack.items.push_back(std::move(e));
        }
    }
    catch (const std::exception &ex)
    {
        // A parse failure is a build defect (the packs are embedded, not
        // user files) — log loudly, return what parsed, never throw into
        // a game round.
        LOG_INFO("Curriculum: FAILED to parse {}: {}\n", name, ex.what());
    }
    return pack;
}

VocabPack parseVocabPack(const unsigned char *data, unsigned int size, const char *name)
{
    VocabPack pack;
    try
    {
        const YAML::Node root = YAML::Load(std::string(reinterpret_cast<const char *>(data), size));
        pack.source = root["source"] ? root["source"].as<std::string>() : "";
        pack.level = root["level"] ? root["level"].as<std::string>() : "";
        for (const auto &item : root["items"])
        {
            WordEntry e;
            e.word = item["word"].as<std::string>();
            e.reading = item["reading"] ? item["reading"].as<std::string>() : "";
            e.base = stripMarkers(e.word);
            pack.items.push_back(std::move(e));
        }
    }
    catch (const std::exception &ex)
    {
        LOG_INFO("Curriculum: FAILED to parse {}: {}\n", name, ex.what());
    }
    return pack;
}

GrammarPack parseGrammarPack(const unsigned char *data, unsigned int size, const char *name)
{
    GrammarPack pack;
    try
    {
        const YAML::Node root = YAML::Load(std::string(reinterpret_cast<const char *>(data), size));
        pack.source = root["source"] ? root["source"].as<std::string>() : "";
        pack.level = root["level"] ? root["level"].as<std::string>() : "";
        for (const auto &lessonNode : root["lessons"])
        {
            const int lesson = lessonNode["lesson"] ? lessonNode["lesson"].as<int>() : 0;
            for (const auto &p : lessonNode["patterns"])
            {
                GrammarPattern g;
                g.pattern = p["pattern"].as<std::string>();
                g.lesson = lesson;
                g.page = p["page"] ? p["page"].as<int>() : 0;
                g.note = p["note"] ? p["note"].as<std::string>() : "";
                if (pack.minLesson == 0 || lesson < pack.minLesson)
                {
                    pack.minLesson = lesson;
                }
                pack.maxLesson = (std::max)(pack.maxLesson, lesson);
                pack.patterns.push_back(std::move(g));
            }
        }
    }
    catch (const std::exception &ex)
    {
        LOG_INFO("Curriculum: FAILED to parse {}: {}\n", name, ex.what());
    }
    return pack;
}

} // namespace

const KanjiPack &kanjiN5()
{
    static const KanjiPack pack =
        parseKanjiPack(kaiwa_CurriculumKanjiN5Data, kaiwa_CurriculumKanjiN5Size, "kanji_n5.yml");
    return pack;
}

const KanjiPack &kanjiN4()
{
    static const KanjiPack pack =
        parseKanjiPack(kaiwa_CurriculumKanjiN4Data, kaiwa_CurriculumKanjiN4Size, "kanji_n4.yml");
    return pack;
}

const VocabPack &vocabN4()
{
    static const VocabPack pack =
        parseVocabPack(kaiwa_CurriculumVocabN4Data, kaiwa_CurriculumVocabN4Size, "vocab_n4.yml");
    return pack;
}

const GrammarPack &grammarShokyu2()
{
    static const GrammarPack pack = parseGrammarPack(kaiwa_CurriculumGrammarShokyu2Data,
                                                     kaiwa_CurriculumGrammarShokyu2Size, "grammar_shokyu2.yml");
    return pack;
}

std::string stripMarkers(const std::string &word)
{
    std::string out;
    out.reserve(word.size());

    // Drop every ～ (U+FF5E fullwidth tilde, as the packs normalize it) —
    // it marks an affix slot, not characters of the word.
    for (std::size_t i = 0; i < word.size();)
    {
        if (word.compare(i, 3, "\xEF\xBD\x9E") == 0) // ～
        {
            i += 3;
            continue;
        }
        out += word[i];
        ++i;
    }

    // Strip ONE trailing parenthesized marker — (する), (な), or a
    // disambiguation hint — ASCII or fullwidth parens. Only at the end:
    // parentheses elsewhere are part of the printed headword.
    const auto stripTrailing = [&](const std::string &open, const std::string &close)
    {
        if (out.size() < open.size() + close.size() ||
            out.compare(out.size() - close.size(), close.size(), close) != 0)
        {
            return false;
        }
        const auto openPos = out.rfind(open);
        if (openPos == std::string::npos || openPos == 0)
        {
            return false; // no opener, or the WHOLE word is the group
        }
        out.erase(openPos);
        return true;
    };
    if (!stripTrailing("(", ")"))
    {
        stripTrailing("\xEF\xBC\x88", "\xEF\xBC\x89"); // （ ）
    }
    return out;
}

} // namespace Kotoba::Curriculum
