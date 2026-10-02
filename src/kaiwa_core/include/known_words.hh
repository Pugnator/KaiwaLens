/**
 * @file known_words.hh
 * @brief The words the learner knows (spec 032 T059, data-model.md "Known
 *        words"): their Anki study items and their KaiwaLens word list.
 *
 * The set holds each known word as written and as read: an Anki item's
 * surface and reading, and every kanji spelling and reading of each JMdict
 * entry in the word list. SentenceSearch asks it whether a sentence's word
 * is known (`KnownWords` in Lua).
 *
 * Rebuilt after an Anki import and after "Add to my words". A database that
 * is not there is a source with nothing in it, not an error: a learner who
 * never imported from Anki knows the words on their list.
 *
 * Threading: any thread; the set is guarded.
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstddef>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace Notes
{
class KAIWA_API KnownWords
{
  public:
    /// Where the two lists are read from; empty means the default
    /// (<db>/ankiconnect.db3 beside the corpus, and the user database).
    struct Sources
    {
        std::string ankiDatabase;
        std::string userDatabase;
    };

    /// The process's set, built from the default databases on first use.
    static KnownWords &shared();

    /// Read both lists again from @p sources, replacing the set.
    void build(const Sources &sources = {});
    /// Read them again from the sources of the last build.
    void refresh();

    bool contains(const std::string &word) const;
    /// Every known word, sorted.
    std::vector<std::string> words() const;
    std::size_t size() const;
    bool empty() const;

  private:
    void ensureBuilt();

    mutable std::mutex mutex_;
    std::unordered_set<std::string> words_;
    Sources sources_;
    bool built_ = false;
};
} // namespace Notes
