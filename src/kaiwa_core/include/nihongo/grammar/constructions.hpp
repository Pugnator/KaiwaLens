/**
 * @file constructions.hpp
 * @brief Multi-morpheme grammar construction recognition (issue #271)
 *
 * Names the auxiliary chains that single-token analysis cannot see:
 * 行かなければならない tokenizes into five morphemes, none of which alone
 * means "obligation". Backed by the Lua `Constructions` catalogue.
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "kaiwa_api.hpp"

namespace Grammar
{
  /// One recognized construction within a text span.
  struct ConstructionMatch
  {
    std::string surface; ///< Matched text (e.g. "なければならない")
    std::string id;      ///< Stable pattern id (e.g. "obligation")
    std::string name;    ///< Display name (e.g. "～なければならない (obligation)")
    std::string meaning; ///< Learner-facing meaning template
    std::size_t from = 0; ///< Codepoint offset, inclusive (tokenizer convention)
    std::size_t to = 0;   ///< Codepoint offset, exclusive
  };

  /**
   * @brief Finds known grammar constructions in a text span.
   *
   * Thin bridge over the Lua `Constructions` module (declarative pattern
   * catalogue — contributor-editable without recompiling). Same threading
   * contract as the stemmer: instances are not thread-safe; use from the
   * Lua/grammar call chain.
   */
  class ConstructionFinder
  {
  public:
    KAIWA_API ConstructionFinder();
    KAIWA_API ~ConstructionFinder();

    ConstructionFinder(const ConstructionFinder &) = delete;
    ConstructionFinder &operator=(const ConstructionFinder &) = delete;

    /// Scan @p utf8 for known constructions. Returns matches in text order;
    /// empty on no match or on analysis failure (never throws).
    KAIWA_API std::vector<ConstructionMatch> find(const std::string &utf8) const;

  private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
  };
} // namespace Grammar
