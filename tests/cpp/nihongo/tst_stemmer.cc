#include <gtest/gtest.h>

#include "nihongo/grammar/stemmer_base.hpp"
#include <algorithm>
#include <string>
#include <unordered_set>
#include <vector>

namespace
{
  using Grammar::BaseStemmer;
  using Grammar::StemMatch;

  class StemmerUnderTest : public BaseStemmer
  {
  public:
    StemmerUnderTest() : BaseStemmer("") {}
    explicit StemmerUnderTest(const std::string &word) : BaseStemmer(word) {}
  };

  bool contains(const std::vector<std::string> &values, const std::string &needle)
  {
    return std::find(values.begin(), values.end(), needle) != values.end();
  }

  const StemMatch *findMatch(const std::vector<StemMatch> &details, const std::string &base)
  {
    const auto entry = std::find_if(details.begin(), details.end(), [&base](const StemMatch &match) {
      return match.base == base;
    });
    if (entry == details.end())
    {
      return nullptr;
    }
    return &(*entry);
  }

  TEST(Stemmer, IchidanPlainForms)
  {
    struct TestCase
    {
      std::string word;
      std::string base;
      std::string method;
    };

    const std::vector<TestCase> cases{
        {"食べます", "食べる", "presentPoliteForm"},
        {"食べた", "食べる", "pastSimpleForm"},
        {"食べない", "食べる", "presentSimpleNegativeForm"},
        {"食べ", "食べる", "formalConjunctiveForm"},
        {"見て", "見る", "conjunctiveForm"},
        {"起きたい", "起きる", "desireForm"}};

  StemmerUnderTest stemmer;

    for (const auto &test : cases)
    {
      stemmer.word(test.word);
      const auto ichidan = stemmer.ichidanPlainForms();
      EXPECT_TRUE(contains(ichidan, test.base)) << "Expected ichidan base " << test.base << " not found for " << test.word;

      const auto details = stemmer.ichidanDetails();
      const auto *entry = findMatch(details, test.base);
      ASSERT_NE(entry, nullptr) << "Missing ichidan detail for base " << test.base;
      EXPECT_TRUE(contains(entry->matches, test.method))
          << "Expected ichidan match " << test.method << " for word " << test.word;
    }
  }

  TEST(Stemmer, GodanPlainForms)
  {
    struct TestCase
    {
      std::string word;
      std::string base;
      std::string method;
    };

    const std::vector<TestCase> cases{
        {"書いた", "書く", "pastSimpleForm"},
        {"書いて", "書く", "conjunctiveForm"},
        {"書いている", "書く", "presentContinuousForm"},
        {"読んで", "読む", "conjunctiveForm"},
        {"泳いだ", "泳ぐ", "pastSimpleForm"},
        {"行った", "行く", "pastSimpleForm"}};

  StemmerUnderTest stemmer;

    for (const auto &test : cases)
    {
      stemmer.word(test.word);
      const auto godan = stemmer.godanPlainForms();
      EXPECT_TRUE(contains(godan, test.base)) << "Expected godan base " << test.base << " not found for " << test.word;

      const auto details = stemmer.godanDetails();
      const auto *entry = findMatch(details, test.base);
      ASSERT_NE(entry, nullptr) << "Missing godan detail for base " << test.base;
      EXPECT_TRUE(contains(entry->matches, test.method))
          << "Expected godan match " << test.method << " for word " << test.word;
    }
  }

  TEST(Stemmer, IrregularPlainForms)
  {
    struct TestCase
    {
      std::string word;
      std::string base;
      std::string method;
    };

    const std::vector<TestCase> cases{
        {"した", "する", "pastSimpleForm"},
        {"しない", "する", "presentSimpleNegativeForm"},
        {"こない", "くる", "presentSimpleNegativeForm"},
        {"あった", "ある", "pastSimpleForm"}};

  StemmerUnderTest stemmer;

    for (const auto &test : cases)
    {
      stemmer.word(test.word);
      const auto irregular = stemmer.irregularPlainForms();
      EXPECT_TRUE(contains(irregular, test.base)) << "Expected irregular base " << test.base << " not found for " << test.word;

      const auto details = stemmer.irregularDetails();
      const auto *entry = findMatch(details, test.base);
      ASSERT_NE(entry, nullptr) << "Missing irregular detail for base " << test.base;
      EXPECT_TRUE(contains(entry->matches, test.method))
          << "Expected irregular match " << test.method << " for word " << test.word;
    }
  }

  TEST(Stemmer, AllPlainFormsAreUnique)
  {
    StemmerUnderTest stemmer("書いている");
    const auto allGodan = stemmer.allPlainForms();
    EXPECT_TRUE(contains(allGodan, "書く"));

    std::unordered_set<std::string> seen;
    for (const auto &base : allGodan)
    {
      const auto inserted = seen.insert(base).second;
      EXPECT_TRUE(inserted) << "Duplicate base detected in combined list: " << base;
    }

    stemmer.word("した");
    const auto mixed = stemmer.allPlainForms();
    EXPECT_TRUE(contains(mixed, "する"));

    seen.clear();
    for (const auto &base : mixed)
    {
      const auto inserted = seen.insert(base).second;
      EXPECT_TRUE(inserted) << "Duplicate base detected in combined list: " << base;
    }
  }
} // namespace
