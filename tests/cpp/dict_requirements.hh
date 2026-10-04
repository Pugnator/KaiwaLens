/**
 * @file dict_requirements.hh
 * @brief Declare a test's dictionary needs without mutating the user's corpus.
 *
 * Issue #288: several suites used to call `updateXxx(true)` from SetUp when a
 * dictionary looked empty. `force = true` **drops and re-imports** the real
 * corpus at %APPDATA%/KaiwaLens/db/corpus.db3 — the same database the
 * installed app uses. A transient false-empty reading (an interrupted run
 * leaving a lock, a WAL not yet checkpointed, a permissions hiccup) therefore
 * escalated into destroying and re-downloading hundreds of megabytes, and the
 * suite only survived because the network happened to be available.
 *
 * Tests declare what they need and skip when it is absent. Populating the
 * corpus is an explicit user action (`kaiwa_cli dict update`), never a side
 * effect of running tests.
 */

#pragma once

#include <gtest/gtest.h>

#include "dicts/dict_mgmt.hh"

#include <initializer_list>
#include <string>
#include <vector>

namespace KaiwaTest
{
enum class Dict
{
    Kanji,
    KanjiVg,
    JmDict,
    Jlpt,
    Tatoeba,
    TatoebaAudio,
    UniDic
};

inline bool isPopulated(Dict dictionary)
{
    switch (dictionary)
    {
    case Dict::Kanji:
        return !DictManagement::isKanjiEmpty();
    case Dict::KanjiVg:
        return !DictManagement::isKanjiVGEmpty();
    case Dict::JmDict:
        return !DictManagement::isJmDictEmpty();
    case Dict::Jlpt:
        return !DictManagement::isJLPTdictEmpty();
    case Dict::Tatoeba:
        return !DictManagement::isTatoebaDictEmpty();
    case Dict::TatoebaAudio:
        return !DictManagement::isTatoebaAudioEmpty();
    case Dict::UniDic:
        return !DictManagement::isUniDicEmpty();
    }
    return false;
}

inline const char *dictionaryName(Dict dictionary)
{
    switch (dictionary)
    {
    case Dict::Kanji:
        return "KANJIDICT";
    case Dict::KanjiVg:
        return "KANJI_VG";
    case Dict::JmDict:
        return "JMDICT";
    case Dict::Jlpt:
        return "JLPT";
    case Dict::Tatoeba:
        return "TATOEBA";
    case Dict::TatoebaAudio:
        return "TATOEBA_AUDIO";
    case Dict::UniDic:
        return "UNIDIC";
    }
    return "?";
}

/// Names of the requested dictionaries that are not populated.
inline std::vector<std::string> missingDictionaries(std::initializer_list<Dict> required)
{
    std::vector<std::string> missing;
    for (Dict dictionary : required)
    {
        if (!isPopulated(dictionary))
        {
            missing.emplace_back(dictionaryName(dictionary));
        }
    }
    return missing;
}

inline std::string join(const std::vector<std::string> &values)
{
    std::string joined;
    for (const auto &value : values)
    {
        if (!joined.empty())
        {
            joined += ", ";
        }
        joined += value;
    }
    return joined;
}

/// True when the caller explicitly opted into tests that modify the corpus.
inline bool dictionaryMutationAllowed()
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    const char *value = std::getenv("KAIWA_TEST_ALLOW_DICT_UPDATE");
    return value != nullptr && value[0] == '1';
}
} // namespace KaiwaTest

/// Skip the current test unless every named dictionary is populated.
#define KAIWA_SKIP_WITHOUT_DICTS(...)                                                                                  \
    do                                                                                                                 \
    {                                                                                                                  \
        const auto kaiwaMissing = ::KaiwaTest::missingDictionaries({__VA_ARGS__});                                     \
        if (!kaiwaMissing.empty())                                                                                     \
        {                                                                                                              \
            GTEST_SKIP() << "Dictionaries not populated: " << ::KaiwaTest::join(kaiwaMissing)                          \
                         << " — run `kaiwa_cli dict update` first. Tests never modify the "                            \
                            "corpus (see issue #288).";                                                                \
        }                                                                                                              \
    } while (false)

/// Skip unless the caller opted into corpus-mutating tests.
#define KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN()                                                                           \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!::KaiwaTest::dictionaryMutationAllowed())                                                                 \
        {                                                                                                              \
            GTEST_SKIP() << "Skipped: this test rebuilds the real corpus. Set "                                        \
                            "KAIWA_TEST_ALLOW_DICT_UPDATE=1 to run it (issue #288).";                                  \
        }                                                                                                              \
    } while (false)
