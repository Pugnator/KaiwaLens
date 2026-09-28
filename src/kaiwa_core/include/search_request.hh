#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <optional>
#include <algorithm>

namespace Nihongo
{
class CorpusBase;
}

namespace Search
{
class SearchRequest
{
  private:
    std::string stringToSearch;
    std::string language = "eng";
    bool searchInWriting = false;
    bool searchInReading = false;
    bool searchInGlossary = false;
    bool searchInExamples = false;
    bool searchOnlyGoodExamples = false;
    bool dummyRequest = true;

  public:
    using Ptr = std::unique_ptr<SearchRequest>;

  public:
    explicit SearchRequest(const std::string &word = "") : stringToSearch(word)
    {
        stringToSearch = replaceWildCards(stringToSearch);
        if (stringToSearch == word)
        {
            // No wildcards found, add * to the beginning
            // stringToSearch = "%" + stringToSearch;
        }

        if (stringToSearch.empty() || (!searchInWriting && !searchInReading && !searchInGlossary && !searchInExamples))
        {
            dummyRequest = true;
        }
        else
        {
            dummyRequest = false;
        }
    }

    bool isDummyRequest() const
    {
        return dummyRequest;
    }

    std::string getStringToSearch() const
    {
        return stringToSearch;
    }

    SearchRequest &setSearchQuery(const std::string &word)
    {
        stringToSearch = replaceWildCards(word);
        if (stringToSearch == word)
        {
            // No wildcards found, add * to the beginning
            // stringToSearch = "%" + stringToSearch;
        }
        return *this;
    }

    SearchRequest &enableSearchInWriting(bool enable = true)
    {
        searchInWriting = enable;
        return *this;
    }

    SearchRequest &enableSearchInReading(bool enable = true)
    {
        searchInReading = enable;
        return *this;
    }

    SearchRequest &enableSearchInGlossary(bool enable = true)
    {
        searchInGlossary = enable;
        return *this;
    }

    SearchRequest &enableSearchInExamples(bool enable = true)
    {
        searchInExamples = enable;
        return *this;
    }

    SearchRequest &enableSearchOnlyGoodExamples(bool enable = true)
    {
        searchOnlyGoodExamples = enable;
        return *this;
    }

    SearchRequest &setLanguage(std::string_view lang)
    {
        language = lang;
        return *this;
    }

    std::string getLanguage() const
    {
        return language;
    }

    bool shouldSearchInKanji() const
    {
        return searchInWriting;
    }

    bool shouldSearchInReading() const
    {
        return searchInReading;
    }

    bool shouldSearchInGlossary() const
    {
        return searchInGlossary;
    }

    bool shouldSearchInExamples() const
    {
        return searchInExamples;
    }

    bool shouldSearchOnlyGoodExamples() const
    {
        return searchOnlyGoodExamples;
    }

    std::string replaceWildCards(const std::string_view input) const
    {
        std::string output(input);
        std::replace(output.begin(), output.end(), '*', '%');
        std::replace(output.begin(), output.end(), '?', '_');
        return output;
    }
};

class SearchStrategy
{
  public:
    // Strategies are held as shared_ptr made with make_shared<Derived>, whose
    // captured deleter destroys the right type even without this. The virtual
    // destructor makes correctness a property of the class rather than of the
    // ownership style — a switch to unique_ptr must not become UB (#301).
    virtual ~SearchStrategy() = default;

    virtual std::vector<uint32_t> search(const SearchRequest &request) = 0;
    virtual std::string name() const = 0;
};

class DatabaseSearchStrategy : public SearchStrategy
{

  public:
    explicit DatabaseSearchStrategy(const Nihongo::CorpusBase *database) : db(database)
    {
    }
    const Nihongo::CorpusBase *db;
};
} // namespace Search