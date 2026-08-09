/**
 * @file mock_unidic.hpp
 * @brief In-memory IUniDicSource for Lemmatizer unit tests (no database).
 *
 * Takes a map of surface → UniDicEntry and implements longestPrefix via a
 * simple greedy codepoint walk — enough to drive the segment + lemmatize path.
 */

#pragma once

#include "nihongo/grammar/lemmatizer.hpp"
#include "nihongo/unidic_search.hpp"
#include "nihongo/unicode_convert.hpp"

#include <initializer_list>
#include <string>
#include <string_view>
#include <unordered_map>

class MockUniDic : public Grammar::IUniDicSource
{
  public:
    struct Entry
    {
        std::string lemma;
        std::string reading;
        std::string pos1;
        std::string conjugation_type;
        std::string conjugation_form;
        std::int32_t cost = 0;
    };

    MockUniDic(std::initializer_list<std::pair<std::string, Entry>> entries)
    {
        for (auto &[surface, e] : entries)
        {
            map_[surface] = e;
        }
    }

    Search::UniDicEntry lookup(std::string_view surface) const override
    {
        const auto it = map_.find(std::string(surface));
        if (it == map_.end())
        {
            return Search::UniDicEntry{};
        }
        const Entry &e = it->second;
        Search::UniDicEntry r;
        r.surface = std::string(surface);
        r.lemma = e.lemma;
        r.lemma_reading = e.reading;
        r.pos1 = e.pos1;
        r.conjugation_type = e.conjugation_type;
        r.conjugation_form = e.conjugation_form;
        r.found = true;
        return r;
    }

    // Greedy longest-prefix scan in codepoints.
    std::string longestPrefix(std::string_view text) const override
    {
        const std::u32string cp32 = UnicodeConvert::detail::utf8ToUtf32(text);
        for (std::size_t len = cp32.size(); len >= 1; --len)
        {
            const std::string candidate = UnicodeConvert::detail::utf32ToUtf8(cp32.substr(0, len));
            if (map_.count(candidate))
            {
                return candidate;
            }
        }
        return {};
    }

    // All morphemes whose surface is a codepoint-prefix of `text`, each with cost.
    std::vector<Grammar::MorphCandidate> commonPrefixes(std::string_view text) const override
    {
        std::vector<Grammar::MorphCandidate> out;
        const std::u32string cp32 = UnicodeConvert::detail::utf8ToUtf32(text);
        for (std::size_t len = 1; len <= cp32.size(); ++len)
        {
            const std::string surface = UnicodeConvert::detail::utf32ToUtf8(cp32.substr(0, len));
            const auto it = map_.find(surface);
            if (it == map_.end())
            {
                continue;
            }
            const Entry &e = it->second;
            Grammar::MorphCandidate c;
            c.surface = surface;
            c.lemma = e.lemma;
            c.reading = e.reading;
            c.pos = e.pos1;
            c.conjugation_type = e.conjugation_type;
            c.conjugation_form = e.conjugation_form;
            c.cost = e.cost;
            out.push_back(std::move(c));
        }
        return out;
    }

  private:
    std::unordered_map<std::string, Entry> map_;
};
