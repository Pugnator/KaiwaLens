#pragma once

#include "word_examples.hh"
#include "metrics/sql_trace.hh"
#include <cstdint>
#include <string>
#include <algorithm>
#include <cctype>
#include <utility>
#include "kaiwalens.hh"
#include "logger/log.hpp"
#include <atomic>
#include <thread>
#include <mutex>
#include <functional>
#include <deque>
#include <list>
#include <unordered_map>
#include <vector>
#include <optional>
#include <readerwriterqueue.h>
#include "lookup_log.hh"

using namespace moodycamel;

inline std::string trimTrailingWhitespaceCopy(const std::string &value)
{
    std::string result = value;
    while (!result.empty())
    {
        uint8_t ch = static_cast<uint8_t>(result.back());
        if (!std::isspace(ch))
        {
            break;
        }
        result.pop_back();
    }
    return result;
}

// ExampleToken and ExampleSentence: word_examples.hh (spec 031 T016).

class WordInfo
{
  public:
    /// @param surface The form as it appeared in the scanned text, when the
    ///        lookup came from a token. Kept so the card can put the reading
    ///        over the conjugated word the user is actually looking at
    ///        (#289 §3); empty when the entry was reached some other way.
    /// The example sentences come as text; describeExampleWords cuts them
    /// into words when the card's Examples page asks for them.
    explicit WordInfo(uint32_t id, bool includeExamples = true, std::string surface = {});
    void addReading(const std::string &reading)
    {
        auto cleaned = trimTrailingWhitespaceCopy(reading);
        if (!cleaned.empty())
        {
            readings_.push_back(std::move(cleaned));
        }
    }
    void addReading(const std::vector<std::string> &readings)
    {
        readings_.reserve(readings_.size() + readings.size());
        for (const auto &value : readings)
        {
            addReading(value);
        }
    }
    void addMeaning(const std::string &meaning)
    {
        auto cleaned = trimTrailingWhitespaceCopy(meaning);
        if (!cleaned.empty())
        {
            meanings_.push_back(std::move(cleaned));
        }
    }
    void addMeaning(const std::vector<std::string> &meanings)
    {
        meanings_.reserve(meanings_.size() + meanings.size());
        for (const auto &value : meanings)
        {
            addMeaning(value);
        }
    }
    void addExample(ExampleSentence example)
    {
        if (!example.japanese.empty())
        {
            examples_.push_back(std::move(example));
        }
    }
    void addKanji(const std::string &kanji)
    {
        auto cleaned = trimTrailingWhitespaceCopy(kanji);
        if (cleaned.empty())
        {
            return;
        }

        if (std::find(kanji_.begin(), kanji_.end(), cleaned) == kanji_.end())
        {
            kanji_.push_back(std::move(cleaned));
        }
    }
    void addKanji(const std::vector<std::string> &kanji)
    {
        for (const auto &literal : kanji)
        {
            addKanji(literal);
        }
    }
    void clear()
    {
        id_ = 0;
        readings_.clear();
        meanings_.clear();
        examples_.clear();
        kanji_.clear();
        surface_.clear();
    }

    uint32_t getId() const
    {
        return id_;
    }
    const std::vector<std::string> &getReadings() const
    {
        return readings_;
    }
    const std::vector<std::string> &getMeanings() const
    {
        return meanings_;
    }
    const std::vector<ExampleSentence> &getExamples() const
    {
        return examples_;
    }
    std::vector<ExampleSentence> &getExamples()
    {
        return examples_;
    }
    const std::vector<std::string> &getKanji() const
    {
        return kanji_;
    }
    /// The token text this entry was matched from — conjugated, as scanned.
    /// Empty when the entry was not reached through a token.
    const std::string &getSurface() const
    {
        return surface_;
    }

  private:
    uint32_t id_;
    std::vector<std::string> readings_;
    std::vector<std::string> meanings_;
    std::vector<ExampleSentence> examples_;
    std::vector<std::string> kanji_;
    std::string surface_;
};

struct CardDetails; // card_details.hh

class SnippetInfo
{
  public:
    bool ok = false;
    /// What the card shows beyond the entries (card_details.hh), made with
    /// them on the worker; null where nobody installed a builder.
    std::shared_ptr<const CardDetails> details;
    void clear()
    {
        ok = false;
        words_.clear();
    }

    void addWordInfo(const WordInfo &wordInfo)
    {
        words_.push_back(wordInfo);
    }
    void clearWordInfo()
    {
        words_.clear();
    }
    const std::vector<WordInfo> &getWords() const
    {
        return words_;
    }
    std::vector<WordInfo> &getWords()
    {
        return words_;
    }
    /// Some entry has example sentences not yet cut into words. They are cut
    /// when the card's Examples page is opened (describeExampleWords): a
    /// sentence's words cost the scan a few milliseconds, a card holds up to
    /// 160 sentences, and most cards never show that page.
    bool exampleWordsPending() const
    {
        if (exampleWordsDone_)
        {
            return false;
        }
        for (const auto &word : words_)
        {
            if (!word.getExamples().empty())
            {
                return true;
            }
        }
        return false;
    }
    void setExampleWordsDone()
    {
        exampleWordsDone_ = true;
    }

  private:
    std::vector<WordInfo> words_;
    bool exampleWordsDone_ = false;
};

/// One queued lookup: the word plus the line it was met in (#368). The
/// context rides the queue with its word so a burst of hovers cannot pair
/// one word with another word's sentence.
struct SnippetRequest
{
    std::string text;
    std::string context;
};

/// Whether @p utf8 is written entirely in kana — hiragana, katakana, the
/// long mark and the iteration marks. Empty is false: nothing is not kana.
///
/// The question the card asks of the word the reader is looking at. When the
/// answer is yes, the reader is looking at kana, and what they want is the
/// word that is WRITTEN that way.
bool isKanaOnly(const std::string &utf8);

/// Whether the dictionary writes this entry in kana rather than in kanji:
/// either it has no kanji form at all, or JMdict tags it "word usually
/// written using kana alone".
///
/// The tag is the signal that matters and the plain absence of kanji is not
/// enough on its own. こと is the case: 事 HAS a kanji form and is still the
/// entry a reader who typed こと means, because JMdict says that word is
/// usually written in kana. Without the tag it loses to 琴, the zither.
bool isKanaWritten(const std::vector<std::string> &kanjiForms, const std::vector<std::string> &miscTags);

/// How much a kana-written entry is favoured when the looked-up word is
/// itself kana, in the units priority_score_by_id returns (frequency tier
/// 0/50/100 plus an nf bucket of 1..48).
///
/// A weight and deliberately not an override. "Kana writings first" read
/// literally puts 鴇 — the crested ibis, which is genuinely usually written
/// トキ — above 時 for とき, and 嘴 above 橋 for はし. Both are correct
/// about the writing and useless to a reader.
///
/// Measured against the common kana words in tst_snippet_ranking.cc: the
/// bonus has to reach 4 to lift 事 over 琴 for こと, and must stay under 25
/// or だれ starts answering 垂れ instead of 誰. Anywhere in [4, 24] gives
/// the same two corrections and no regressions, so the exact number is not
/// load-bearing; 12 sits in the middle of that window.
inline constexpr uint32_t kKanaWritingBonus = 12;

/**
 * @brief Build the word card's contents for @p snippetText.
 *
 * A function of its inputs: it reads @p search and writes nothing. The hover
 * pipeline calls it on its worker thread; a test calls it with its own
 * DictSearch, which is what makes the card's entry RANKING testable - and the
 * ranking is where the hovered word once lost to its own first character
 * (tests/cpp/ui/tst_snippet_ranking.cc; this said tst_snippet_lookup.cc, a
 * file that has never existed in the tree).
 *
 * @param includeExamples Fetch example sentences per entry. The card is
 *        published once without them and again with them, so it opens
 *        immediately and fills in. They come as text: describeExampleWords
 *        cuts them into words.
 * @param abandon Polled between entries; when it returns true the build stops
 *        early and the partial result must not be published.
 */
SnippetInfo buildSnippetCard(Search::DictSearch &search, const std::string &snippetText, bool includeExamples,
                             const std::function<bool()> &abandon = {});

/**
 * @brief Cut every example sentence of @p info into words (Segmenter::words),
 * each with what the dictionary says of it, and mark @p info done.
 *
 * @param abandon Polled between sentences; true stops the work, and the
 *        function returns false with @p info only partly described.
 */
bool describeExampleWords(Search::DictSearch &search, SnippetInfo &info, const std::function<bool()> &abandon = {});

class SnippetProcessor
{
  public:
    /// Hover-lookup pipeline: owns a worker thread and a private DictSearch.
    ///
    /// Threading: the accessors below are individually safe (snapshot() takes
    /// a shared_ptr copy; the queue is lock-free). Access to the search object
    /// goes through lockSearch(), which cannot be used without holding the
    /// lock — the previous bare-pointer accessor was ignored by half its
    /// callers (#328).
    ///
    /// Lifetime: function-local static. The worker thread is started in the
    /// constructor and joined in the destructor, so stop() must be called
    /// before exit or shutdown blocks on an in-flight lookup.
    static SnippetProcessor &get();

    /// Whether the singleton has been constructed. Shutdown paths need
    /// this: get() CONSTRUCTS on first use — opening the corpus and
    /// starting the worker — and building the whole lookup pipeline just
    /// to stop it turned the game's exit into seconds of disk work (#360).
    static bool exists();

    /// @param context The full line @p snippetText was met in — recorded
    /// into the user's lookup history (#368) when the lookup completes
    /// un-superseded. "" for sources with no line (clipboard).
    /// Queue @p snippetText for lookup. False, and nothing queued, when it
    /// has no Japanese in it (PopupText::hasJapanese) or the queue is full;
    /// a caller must not switch to the card then.
    bool addSnippet(const std::string &snippetText, const std::string &context = {});
    bool addSnippet(const std::wstring &snippetText, const std::string &context = {});
    std::string getNextWordSnippet();
    /// Cheap snapshot of the current result — a shared_ptr copy, never null.
    /// The word-info window renders every frame; returning SnippetInfo by value
    /// deep-copied every word/reading/meaning/example per frame (#284).
    std::shared_ptr<const SnippetInfo> snapshot() const;
    /**
     * @brief The search object with its lock held for the handle's lifetime.
     *
     * DictSearch is not internally synchronized — each sub-search owns
     * prepared-statement and LRU caches — so concurrent use corrupts them.
     * The old shape returned a bare pointer next to a mutex the caller was
     * asked to remember, and two of four callers did not (#328). Handing back
     * a locked handle removes the option.
     *
     * @code
     *   auto search = SnippetProcessor::get().lockSearch();
     *   if (search) { auto ids = search->jmdict->id_by_kanji(term); }
     * @endcode
     *
     * Held for as long as the handle lives, so scope it to the queries and do
     * not hold it across a render. Not recursive: code already running under
     * the lock must use getSearchUnlocked().
     */
    class SearchHandle
    {
      public:
        SearchHandle(const std::unique_ptr<Search::DictSearch> &search, std::mutex &mutex)
            : lock_(mutex), search_(search.get())
        {
        }

        Search::DictSearch *operator->() const
        {
            return search_;
        }
        Search::DictSearch &operator*() const
        {
            return *search_;
        }
        Search::DictSearch *get() const
        {
            return search_;
        }
        explicit operator bool() const
        {
            return search_ != nullptr;
        }

      private:
        Kaiwa::Metrics::SqlLock lock_;
        Search::DictSearch *search_;
    };

    [[nodiscard]] SearchHandle lockSearch()
    {
        // Counted while waiting, so a background prefetch holding the lock
        // can see somebody wants it and step aside at its next entry. The
        // render thread takes this lock (the card's kanji rows, the reading
        // strip's tokenizer); a prefetch must never make it wait long.
        searchWaiters_.fetch_add(1, std::memory_order_acq_rel);
        SearchHandle handle(search_, searchMutex_);
        searchWaiters_.fetch_sub(1, std::memory_order_acq_rel);
        return handle;
    }

    /// The search object WITHOUT taking the lock. Only for code already
    /// running under it — the worker's own lookup path, where taking a
    /// non-recursive mutex a second time would deadlock. Everywhere else
    /// wants lockSearch().
    Search::DictSearch *getSearchUnlocked()
    {
        return search_.get();
    }
    /// Exposed for the worker, which holds the lock across a whole lookup
    /// rather than per query. New call sites should prefer lockSearch().
    std::mutex &searchMutex()
    {
        return searchMutex_;
    }
    void clearSnippet();

    /**
     * @brief Build these cards in the background, ahead of any hover.
     *
     * Called when OCR popups appear, with the lookups a hover or click on
     * them would send. The worker builds them while nobody is asking for
     * anything, and a hover whose lookup is already built is answered from
     * the pool at once, examples included, instead of starting two passes
     * from nothing.
     *
     * Replaces whatever was still waiting: a new capture makes the old
     * one's unbuilt words the least likely to be pointed at. Cards already
     * built stay in the pool.
     *
     * Never in the way. The worker serves a real lookup first, and a
     * prefetch in progress steps aside at its next entry when one arrives
     * or when anything else wants the search lock.
     */
    void prefetch(std::vector<std::string> lookups);

    /// Forget every pooled card. For when what a card shows can change
    /// under it - the settings were reloaded.
    void clearPool();

    /// What makes a card's details (buildCardDetails): called on the
    /// worker, with the search lock held, for every card it builds. The
    /// application installs it; a test or the bench need not.
    using DetailsBuilder = std::function<std::shared_ptr<const CardDetails>(
        Search::DictSearch &search, const std::string &snippet, const SnippetInfo &info)>;
    void setDetailsBuilder(DetailsBuilder builder);

    /// The lookup history of @p snippet (#368), read on the worker once this
    /// lookup was recorded; nothing until then, or for another word.
    std::optional<Notes::LookupStats> lookupStats(const std::string &snippet) const;

    void stop()
    {
        shouldStop_ = true;
    }
    void setFetchExamples(bool enable)
    {
        fetchExamples_.store(enable, std::memory_order_release);
    }
    bool shouldFetchExamples() const
    {
        return fetchExamples_.load(std::memory_order_acquire);
    }
    bool isLoading() const
    {
        return isLoading_.load(std::memory_order_acquire);
    }
    /// The card's Examples page is open on a card whose example sentences
    /// are still text: the worker cuts them into words when no lookup is
    /// waiting, and publishes the card again. Cheap; call it every frame.
    void requestExampleWords()
    {
        exampleWordsWanted_.store(true, std::memory_order_release);
    }

  private:
    SnippetInfo buildInfoForSnippet(const std::string &snippetText);
    std::string wstring_to_utf8(const std::wstring &str);
    void workerThread();
    SnippetProcessor();
    SnippetProcessor(const SnippetProcessor &) = delete;
    SnippetProcessor(SnippetProcessor &&) = delete;
    SnippetProcessor &operator=(const SnippetProcessor &) = delete;
    SnippetProcessor &operator=(SnippetProcessor &&) = delete;
    ~SnippetProcessor();

    /**
     * @brief Build the card contents for @p snippetText.
     *
     * @param includeExamples Fetch example sentences per entry. The card is
     *        published once without them and again with them, so it opens
     *        immediately and fills in.
     * @param abandon Polled between entries; when it returns true the build
     *        stops early and the partial result must not be published. The
     *        worker is single-threaded, so a hover that is no longer wanted
     *        is a hover that is delaying the one that is.
     */
    SnippetInfo buildInfoCore(const std::string &snippetText, bool includeExamples,
                              const std::function<bool()> &abandon = {},
                              std::shared_ptr<const CardDetails> details = nullptr);

    /// Read @p lookup's history after it was recorded, for lookupStats().
    void publishStats(const std::string &lookup);
    std::mutex detailsBuilderMutex_;
    DetailsBuilder detailsBuilder_;

    std::atomic<bool> shouldStop_;
    // Blocking queue: the worker wakes on enqueue instead of polling — the old
    // 100 ms sleep added up to 100 ms to every hover lookup (#284).
    std::unique_ptr<BlockingReaderWriterQueue<SnippetRequest>> snipQ_;
    std::unique_ptr<ReaderWriterQueue<std::string>> resultsQ_;
    std::thread workerThread_;

    std::unique_ptr<Search::DictSearch> search_;
    std::mutex searchMutex_;
    /// Threads blocked in lockSearch() right now. See lockSearch.
    std::atomic<int32_t> searchWaiters_{0};

    // ── The card pool ──────────────────────────────────────────────
    //
    // Finished cards by the exact string a lookup sends, most recently
    // used first. Every completed card goes in, prefetched or not, so a
    // word hovered twice is built once.
    struct PooledCard
    {
        std::shared_ptr<const SnippetInfo> info;
        /// Built with example sentences. A card without them is no answer
        /// while examples are switched on.
        bool withExamples = false;
    };
    /// Enough for every word of a dense capture plus the last several;
    /// a card is a few kilobytes. [H] - not measured against real pages.
    static constexpr std::size_t kPoolCapacity = 256;
    std::mutex poolMutex_;
    std::list<std::string> poolOrder_;
    std::unordered_map<std::string, std::pair<PooledCard, std::list<std::string>::iterator>> pool_;

    std::shared_ptr<const SnippetInfo> poolFind(const std::string &lookup, bool needExamples);
    void poolStore(const std::string &lookup, std::shared_ptr<const SnippetInfo> info, bool withExamples);

    /// Lookups waiting to be prefetched, in reading order.
    std::mutex prefetchMutex_;
    std::deque<std::string> prefetch_;
    /// Build the next waiting card, if any. False when there was nothing
    /// to do, so the worker can go back to blocking.
    bool runOnePrefetch();

    /// Cut the shown card's example sentences into words, when asked
    /// (requestExampleWords). False when there was nothing to do.
    bool runExampleWords();
    std::atomic<bool> exampleWordsWanted_{false};
    /// What the worker last published and for which lookup, so a card it
    /// fills in later goes back into the pool under its own key. Worker
    /// thread only.
    std::shared_ptr<const SnippetInfo> served_;
    std::string servedLookup_;

    std::string processedSnippet_;
    /// The user's lookup history (#368). Constructed on the worker thread
    /// (it opens the user database); worker-thread use only.
    std::unique_ptr<Notes::LookupLog> lookupLog_;
    std::shared_ptr<const SnippetInfo> info_ = std::make_shared<const SnippetInfo>();
    mutable std::mutex infoMutex_;
    /// lookupStats()'s answer and its word, under infoMutex_.
    std::string statsFor_;
    Notes::LookupStats stats_;
    std::atomic<bool> isLoading_;
    std::atomic<bool> fetchExamples_;
};