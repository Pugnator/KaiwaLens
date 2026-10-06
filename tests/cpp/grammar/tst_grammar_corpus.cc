/**
 * @file tst_grammar_corpus.cc
 * @brief The grammar corpus against the C++ consumers: the analyzer and the
 *        word card (spec 030, the C++ half of the coverage test).
 *
 * The corpus under tests/data/grammar/ says which forms the reference books
 * describe, with an example surface, its lemma and class for each. The Lua
 * half (tests/lua/test_grammar_corpus.lua) checks the rule chains, the
 * stemmer and the construction finder; this half checks the two paths only
 * C++ can reach: WordAnalyzer::analyze(surface).dictionary_form == lemma,
 * and the card's first entry being the lemma's entry, compared by id as
 * tst_lemma_parity.cc does. Each family's result is compared with the
 * `coverage.by` recorded in the file: a recorded path that stops resolving
 * fails here naming the family, the citation, the example and the path; a
 * path that starts resolving is printed as RAISE. Results are written under
 * tests/data/grammar/third_party/results/ (ignored) for
 * `grammar_corpus.py record`.
 *
 * Corpus-backed: skips without JMdict and UniDic. Suite `GrammarCorpus.*`.
 */
#include <cstdint>
#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "kaiwa_snippet.hh"

#include <dict_search.hh>
#include <luabind/lua_context.hh>
#include <nihongo/grammar/word_analyzer.hh>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace
{

const char *const kSources[] = {"lavrentiev", "kaiser", "makino_tsutsui", "iori", "jamashii"};

struct Example
{
    std::string surface;
    std::string lemma;
    std::string cls;
    std::vector<std::string> paths;
};

struct Family
{
    std::string id;
    std::string citation; ///< "(p. 98, <section sign>51)" as the failure message prints it.
    std::vector<std::string> recordedBy;
    std::vector<Example> examples;
};

/// The repository root: the tests run from build/bin, from build, or from the root.
std::filesystem::path repositoryRoot()
{
    for (const auto *candidate : {".", "..", "../.."})
    {
        const std::filesystem::path path = std::filesystem::path(candidate) / "tests" / "data" / "grammar";
        if (std::filesystem::is_directory(path))
        {
            return std::filesystem::absolute(candidate).lexically_normal();
        }
    }
    return {};
}

std::string stringField(lua_State *L, int32_t index, const char *field)
{
    std::string value;
    lua_getfield(L, index, field);
    if (lua_isstring(L, -1))
    {
        size_t length = 0;
        const char *text = lua_tolstring(L, -1, &length);
        value.assign(text, length);
    }
    else if (lua_isinteger(L, -1))
    {
        value = std::to_string(lua_tointeger(L, -1));
    }
    lua_pop(L, 1);
    return value;
}

std::vector<std::string> stringList(lua_State *L, int32_t index, const char *field)
{
    std::vector<std::string> values;
    lua_getfield(L, index, field);
    if (lua_istable(L, -1))
    {
        const int32_t table = lua_absindex(L, -1);
        lua_pushnil(L);
        while (lua_next(L, table) != 0)
        {
            if (lua_isstring(L, -1))
            {
                size_t length = 0;
                const char *text = lua_tolstring(L, -1, &length);
                values.emplace_back(text, length);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return values;
}

/// The first citation as "(p. 98, \xc2\xa751)" (the section sign is written as an escape: the
/// file holds no non-ASCII literal).
std::string firstCitation(lua_State *L, int32_t entry)
{
    std::string text = "(no citation)";
    lua_getfield(L, entry, "citations");
    if (lua_istable(L, -1))
    {
        lua_rawgeti(L, -1, 1);
        if (lua_istable(L, -1))
        {
            const int32_t citation = lua_absindex(L, -1);
            text = "(p. " + stringField(L, citation, "page");
            const std::string paragraph = stringField(L, citation, "paragraph");
            if (!paragraph.empty())
            {
                text += ", \xc2\xa7" + paragraph;
            }
            const std::string number = stringField(L, citation, "entry");
            if (!number.empty())
            {
                text += ", #" + number;
            }
            text += ")";
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return text;
}

/// Every family of one corpus file, read through the shared Lua state.
std::vector<Family> loadFamilies(const std::filesystem::path &file)
{
    std::vector<Family> families;
    LuaScripting::LuaLock lock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    const int32_t top = lua_gettop(L);
    if (luaL_dofile(L, file.string().c_str()) != LUA_OK)
    {
        const std::string error = lua_tostring(L, -1) ? lua_tostring(L, -1) : "unknown error";
        lua_settop(L, top);
        throw std::runtime_error(file.string() + ": " + error);
    }
    const int32_t corpus = lua_absindex(L, -1);
    lua_getfield(L, corpus, "families");
    if (lua_istable(L, -1))
    {
        const int32_t list = lua_absindex(L, -1);
        lua_pushnil(L);
        while (lua_next(L, list) != 0)
        {
            const int32_t entry = lua_absindex(L, -1);
            Family family;
            family.id = stringField(L, entry, "id");
            family.citation = firstCitation(L, entry);
            lua_getfield(L, entry, "coverage");
            if (lua_istable(L, -1))
            {
                family.recordedBy = stringList(L, lua_absindex(L, -1), "by");
            }
            lua_pop(L, 1);
            lua_getfield(L, entry, "examples");
            if (lua_istable(L, -1))
            {
                const int32_t examples = lua_absindex(L, -1);
                lua_pushnil(L);
                while (lua_next(L, examples) != 0)
                {
                    const int32_t example = lua_absindex(L, -1);
                    Example item;
                    item.surface = stringField(L, example, "surface");
                    item.lemma = stringField(L, example, "lemma");
                    item.cls = stringField(L, example, "class");
                    item.paths = stringList(L, example, "paths");
                    family.examples.push_back(std::move(item));
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
            families.push_back(std::move(family));
            lua_pop(L, 1);
        }
    }
    lua_settop(L, top);
    return families;
}

bool contains(const std::vector<std::string> &list, const std::string &value)
{
    return std::find(list.begin(), list.end(), value) != list.end();
}

/// The JMdict entries @p lemma names, as tst_lemma_parity.cc resolves them: a
/// noun + \xe3\x81\x99\xe3\x82\x8b compound (\xe5\x8b\x89\xe5\xbc\xb7\xe3\x81\x99\xe3\x82\x8b) has
/// no entry of its own, so its noun's entries stand for it.
std::vector<uint32_t> entriesOf(Search::DictSearch &search, const std::string &lemma)
{
    std::vector<uint32_t> ids = search.jmdict->id_by_kanji(lemma);
    const auto byReading = search.jmdict->id_by_reading(lemma);
    ids.insert(ids.end(), byReading.begin(), byReading.end());
    constexpr std::string_view kSuru = "\xe3\x81\x99\xe3\x82\x8b"; // suru
    if (ids.empty() && lemma.ends_with(kSuru) && lemma.size() > kSuru.size())
    {
        return entriesOf(search, lemma.substr(0, lemma.size() - kSuru.size()));
    }
    return ids;
}

struct PathResult
{
    bool expected = false; ///< Some example names the path.
    bool resolved = true;  ///< Every example that names it resolved.
    std::vector<std::string> failures;
};

struct FamilyResult
{
    PathResult analyzer;
    PathResult card;
};

class GrammarCorpus : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::UniDic);
        search = std::make_unique<Search::DictSearch>();
        root = repositoryRoot();
        ASSERT_FALSE(root.empty()) << "tests/data/grammar not found from " << std::filesystem::current_path();
    }

    void TearDown() override
    {
        if (SnippetProcessor::exists())
        {
            SnippetProcessor::get().stop();
        }
    }

    FamilyResult check(const Family &family)
    {
        FamilyResult result;
        for (const Example &example : family.examples)
        {
            const std::string label = "example " + example.surface + " -> " + example.lemma + " [" + example.cls + "]";
            if (contains(example.paths, "analyzer"))
            {
                result.analyzer.expected = true;
                const std::string answer = analyzer.analyze(example.surface).dictionary_form;
                if (answer != example.lemma)
                {
                    result.analyzer.resolved = false;
                    result.analyzer.failures.push_back(label + "  path analyzer: dictionary form is " +
                                                       (answer.empty() ? std::string("empty") : answer));
                }
            }
            if (contains(example.paths, "card"))
            {
                result.card.expected = true;
                const SnippetInfo info = buildSnippetCard(*search, example.surface, /*includeExamples=*/false);
                const auto wanted = entriesOf(*search, example.lemma);
                bool leads = false;
                if (!info.getWords().empty())
                {
                    const uint32_t topId = info.getWords().front().getId();
                    leads = std::find(wanted.begin(), wanted.end(), topId) != wanted.end();
                }
                if (!leads)
                {
                    result.card.resolved = false;
                    result.card.failures.push_back(
                        label + "  path card: " +
                        (info.getWords().empty() ? "the card found nothing" : "the card leads with another entry"));
                }
            }
        }
        return result;
    }

    std::unique_ptr<Search::DictSearch> search;
    Grammar::WordAnalyzer analyzer;
    std::filesystem::path root;
};

void writeResults(const std::filesystem::path &dir, const std::string &source,
                  const std::map<std::string, FamilyResult> &results)
{
    std::error_code ignored;
    std::filesystem::create_directories(dir, ignored);
    std::ofstream out(dir / (source + "-cpp.lua"), std::ios::binary);
    out << "-- written by tests/cpp/grammar/tst_grammar_corpus.cc; read by grammar_corpus.py record\nreturn {\n"
        << "  families = {\n";
    for (const auto &[id, result] : results)
    {
        std::string paths;
        if (result.analyzer.expected)
        {
            paths += std::string("analyzer = ") + (result.analyzer.resolved ? "true" : "false");
        }
        if (result.card.expected)
        {
            paths += std::string(paths.empty() ? "" : ", ") + "card = " + (result.card.resolved ? "true" : "false");
        }
        out << "    [\"" << id << "\"] = {paths = {" << paths << "}, rules = {}},\n";
    }
    out << "  },\n  patterns = {\n  },\n}\n";
}

TEST_F(GrammarCorpus, AnalyzerAndCardHoldOrRise)
{
    std::vector<std::string> regressions;
    int32_t families = 0;
    for (const char *source : kSources)
    {
        const std::filesystem::path file = root / "tests" / "data" / "grammar" / (std::string(source) + ".lua");
        if (!std::filesystem::exists(file))
        {
            continue;
        }
        std::vector<Family> loaded;
        ASSERT_NO_THROW(loaded = loadFamilies(file));
        std::map<std::string, FamilyResult> results;
        for (const Family &family : loaded)
        {
            ++families;
            const FamilyResult result = check(family);
            results[family.id] = result;
            const std::string label = std::string(source) + ":" + family.id;
            auto report = [&](const char *path, const PathResult &outcome)
            {
                if (!outcome.expected)
                {
                    return;
                }
                const bool recorded = contains(family.recordedBy, path);
                std::printf("%-42s %s=%s\n", label.c_str(), path, outcome.resolved ? "ok" : "FAIL");
                for (const std::string &failure : outcome.failures)
                {
                    std::printf("  gap  %s  %s\n", label.c_str(), failure.c_str());
                    if (recorded)
                    {
                        regressions.push_back("REGRESSION  " + label + "  " + family.citation + "  " + failure);
                    }
                }
                if (outcome.resolved && !recorded)
                {
                    std::printf("RAISE  %s  %s now resolves on path %s\n", label.c_str(), family.citation.c_str(),
                                path);
                }
            };
            report("analyzer", result.analyzer);
            report("card", result.card);
        }
        writeResults(root / "tests" / "data" / "grammar" / "third_party" / "results", source, results);
    }
    std::printf("%d families checked\n", families);
    for (const std::string &line : regressions)
    {
        std::printf("%s\n", line.c_str());
    }
    EXPECT_TRUE(regressions.empty()) << regressions.size() << " regression(s); the first: "
                                     << (regressions.empty() ? "" : regressions.front());
}

} // namespace
