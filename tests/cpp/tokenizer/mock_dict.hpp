/**
 * @file mock_dict.hpp
 * @brief In-memory ITokenizerDict for tokenizer unit tests (no database).
 */

#pragma once

#include "nihongo/tokenizer.hpp"

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

/// Membership dictionary backed by a fixed word set; ids are assigned 1..N.
class MockDict : public Tokenizer::ITokenizerDict
{
  public:
    MockDict(std::initializer_list<std::u32string> words)
    {
        std::uint32_t id = 1;
        for (const auto &w : words)
        {
            words_.emplace(w, id++);
        }
    }

    bool contains(std::u32string_view word) const override
    {
        return words_.find(std::u32string(word)) != words_.end();
    }

    std::optional<std::uint32_t> lookupId(std::u32string_view word) const override
    {
        const auto it = words_.find(std::u32string(word));
        if (it == words_.end())
        {
            return std::nullopt;
        }
        return it->second;
    }

  private:
    std::unordered_map<std::u32string, std::uint32_t> words_;
};
