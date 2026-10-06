#include <cstdint>
#include <gtest/gtest.h>

#include "nihongo/grammar/stemmer_base.hh"
#include <algorithm>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
using Grammar::BaseStemmer;
using Grammar::StemMatch;

class StemmerUnderTest : public BaseStemmer
{
  public:
    StemmerUnderTest() : BaseStemmer("")
    {
    }
    explicit StemmerUnderTest(const std::string &word) : BaseStemmer(word)
    {
    }
};

bool contains(const std::vector<std::string> &values, const std::string &needle)
{
    return std::find(values.begin(), values.end(), needle) != values.end();
}

const StemMatch *findMatch(const std::vector<StemMatch> &details, const std::string &base)
{
    const auto entry =
        std::find_if(details.begin(), details.end(), [&base](const StemMatch &match) { return match.base == base; });
    if (entry == details.end())
    {
        return nullptr;
    }
    return &(*entry);
}

using VariantDefinition = std::pair<std::string, std::vector<std::string>>;
using VariantCollection = std::unordered_map<std::string, std::vector<std::string>>;
using FormsGetter = std::vector<std::string> (StemmerUnderTest::*)() const;
using DetailsGetter = std::vector<StemMatch> (StemmerUnderTest::*)() const;

std::pair<std::string, std::string> splitLastUtf8Character(const std::string &text)
{
    if (text.empty())
    {
        return {text, std::string()};
    }

    size_t index = text.size();
    while (index > 0)
    {
        --index;
        const uint8_t byte = static_cast<uint8_t>(text[index]);
        if ((byte & 0xC0) != 0x80)
        {
            return {text.substr(0, index), text.substr(index)};
        }
    }
    return {std::string(), text};
}

void addVariant(VariantCollection &collection, const std::string &surface, std::initializer_list<const char *> methods)
{
    auto &list = collection[surface];
    for (const char *method : methods)
    {
        if (std::find(list.begin(), list.end(), method) == list.end())
        {
            list.emplace_back(method);
        }
    }
}

std::vector<VariantDefinition> makeVariantList(VariantCollection collection)
{
    std::vector<VariantDefinition> variants;
    variants.reserve(collection.size());

    for (auto &entry : collection)
    {
        auto &methods = entry.second;
        std::sort(methods.begin(), methods.end());
        methods.erase(std::unique(methods.begin(), methods.end()), methods.end());
        variants.emplace_back(entry.first, std::move(methods));
    }

    std::sort(variants.begin(), variants.end(),
              [](const VariantDefinition &lhs, const VariantDefinition &rhs) { return lhs.first < rhs.first; });

    return variants;
}

void verifyVariants(const std::string &base, const std::vector<VariantDefinition> &variants, FormsGetter formsGetter,
                    DetailsGetter detailsGetter)
{
    StemmerUnderTest stemmer;

    for (const auto &variant : variants)
    {
        const auto &surface = variant.first;
        const auto &methods = variant.second;

        SCOPED_TRACE(std::string("Surface form: ") + surface);

        stemmer.word(surface);

        const auto forms = (stemmer.*formsGetter)();
        EXPECT_TRUE(contains(forms, base)) << "Expected base " << base << " in forms for " << surface;

        const auto details = (stemmer.*detailsGetter)();
        const auto *match = findMatch(details, base);
        ASSERT_NE(match, nullptr) << "Missing detail entry for base " << base << " from surface " << surface;

        for (const auto &method : methods)
        {
            EXPECT_TRUE(contains(match->matches, method)) //-V522
                << "Method " << method << " not recorded for base " << base << " from " << surface;
        }

        const auto allForms = stemmer.allPlainForms();
        EXPECT_TRUE(contains(allForms, base)) << "Combined forms missing base " << base << " for " << surface;
    }
}

std::vector<VariantDefinition> buildIchidanVariants(const std::string &base)
{
    const auto parts = splitLastUtf8Character(base);
    const auto &stem = parts.first;
    const auto &ending = parts.second;
    if (ending != "る")
    {
        throw std::runtime_error("Expected ichidan base to end with る, got " + base);
    }

    VariantCollection variants;

    addVariant(variants, base, {"presentSimpleForm"});
    addVariant(variants, stem + "ない", {"presentSimpleNegativeForm"});
    addVariant(variants, stem + "た", {"pastSimpleForm"});
    addVariant(variants, stem + "なかった", {"pastSimpleNegativeForm"});
    addVariant(variants, stem + "ます", {"presentPoliteForm"});
    addVariant(variants, stem + "ません", {"presentNegativePoliteForm"});
    addVariant(variants, stem + "ました", {"pastPoliteForm"});
    addVariant(variants, stem + "ませんでした", {"pastNegativePoliteForm"});
    addVariant(variants, stem + "られる", {"passiveForm", "potentialForm"});
    addVariant(variants, stem + "させる", {"causativeForm"});
    addVariant(variants, stem + "させられる", {"causativePassiveForm"});
    addVariant(variants, stem, {"formalConjunctiveForm"});
    addVariant(variants, stem + "て", {"conjunctiveForm"});
    addVariant(variants, stem + "れば", {"conditionalForm"});
    addVariant(variants, stem + "たい", {"desireForm"});
    addVariant(variants, stem + "易い", {"easeOfActionForm"});
    addVariant(variants, stem + "難い", {"difficultyOfActionForm"});
    addVariant(variants, stem + "過ぎる", {"excessiveActionForm"});
    addVariant(variants, stem + "ながら", {"simultaneousActionForm"});
    addVariant(variants, stem + "よう", {"volitionalSuggestiveForm"});
    addVariant(variants, stem + "ておく", {"preparednessForm"});
    addVariant(variants, stem + "てある", {"completedAndRemainsForm"});
    addVariant(variants, stem + "てみる", {"attemptForm"});
    addVariant(variants, stem + "てしまう", {"emphatizedCompletedForm"});
    addVariant(variants, stem + "ちゃう", {"accidentalForm"});
    addVariant(variants, stem + "ている", {"presentContinuousForm"});
    addVariant(variants, stem + "ていない", {"presentContinuousNegativeForm"});
    addVariant(variants, stem + "なさい", {"politeImperativeForm"});
    addVariant(variants, stem + "ろ", {"imperativeForm"});
    // 食べたらしい: the past + らしい, as the godan table has it (it was 食べらしい,
    // which pinned the inflector's missing た; spec 030 cases).
    addVariant(variants, stem + "たらしい", {"pastPresumptiveForm"});

    return makeVariantList(std::move(variants));
}

struct GodanRule
{
    const char *a;
    const char *i;
    const char *u;
    const char *e;
    const char *o;
    const char *te;
    const char *ta;
};

std::vector<VariantDefinition> buildGodanVariants(const std::string &base)
{
    static const std::unordered_map<std::string, GodanRule> kRules{
        {"う", {"わ", "い", "う", "え", "お", "って", "った"}}, {"く", {"か", "き", "く", "け", "こ", "いて", "いた"}},
        {"ぐ", {"が", "ぎ", "ぐ", "げ", "ご", "いで", "いだ"}}, {"す", {"さ", "し", "す", "せ", "そ", "して", "した"}},
        {"つ", {"た", "ち", "つ", "て", "と", "って", "った"}}, {"ぬ", {"な", "に", "ぬ", "ね", "の", "んで", "んだ"}},
        {"ぶ", {"ば", "び", "ぶ", "べ", "ぼ", "んで", "んだ"}}, {"む", {"ま", "み", "む", "め", "も", "んで", "んだ"}},
        {"る", {"ら", "り", "る", "れ", "ろ", "って", "った"}}};

    static const std::unordered_map<std::string, std::pair<std::string, std::string>> kSpecialTeTa{
        {"行く", {"って", "った"}}, {"いく", {"って", "った"}}, {"逝く", {"って", "った"}}, {"往く", {"って", "った"}}};

    const auto parts = splitLastUtf8Character(base);
    const auto &stem = parts.first;
    const auto &ending = parts.second;

    const auto ruleIt = kRules.find(ending);
    if (ruleIt == kRules.end())
    {
        throw std::runtime_error("Unknown godan ending for base " + base);
    }

    const GodanRule &rule = ruleIt->second;
    std::string teSuffix = rule.te;
    std::string taSuffix = rule.ta;
    if (const auto special = kSpecialTeTa.find(base); special != kSpecialTeTa.end())
    {
        teSuffix = special->second.first;
        taSuffix = special->second.second;
    }

    VariantCollection variants;
    addVariant(variants, base, {"presentSimpleForm"});
    addVariant(variants, stem + rule.a + std::string("ない"), {"presentSimpleNegativeForm"});
    addVariant(variants, stem + taSuffix, {"pastSimpleForm"});
    addVariant(variants, stem + rule.a + std::string("なかった"), {"pastSimpleNegativeForm"});
    addVariant(variants, stem + rule.i + std::string("ます"), {"presentPoliteForm"});
    addVariant(variants, stem + rule.i + std::string("ません"), {"presentNegativePoliteForm"});
    addVariant(variants, stem + rule.i + std::string("ました"), {"pastPoliteForm"});
    addVariant(variants, stem + rule.i + std::string("ませんでした"), {"pastNegativePoliteForm"});
    addVariant(variants, stem + rule.e + std::string("る"), {"potentialForm"});
    addVariant(variants, stem + rule.a + std::string("れる"), {"passiveForm"});
    addVariant(variants, stem + rule.a + std::string("せる"), {"causativeForm"});
    addVariant(variants, stem + rule.a + std::string("せられる"), {"causativePassiveForm"});
    addVariant(variants, stem + rule.i, {"formalConjunctiveForm"});
    addVariant(variants, stem + teSuffix, {"conjunctiveForm"});
    addVariant(variants, stem + rule.e + std::string("ば"), {"conditionalForm"});
    addVariant(variants, stem + rule.i + std::string("たい"), {"desireForm"});
    addVariant(variants, stem + rule.i + std::string("易い"), {"easeOfActionForm"});
    addVariant(variants, stem + rule.i + std::string("難い"), {"difficultyOfActionForm"});
    addVariant(variants, stem + rule.i + std::string("過ぎる"), {"excessiveActionForm"});
    addVariant(variants, stem + rule.i + std::string("ながら"), {"simultaneousActionForm"});
    addVariant(variants, stem + rule.e, {"imperativeForm"});
    addVariant(variants, stem + rule.i + std::string("なさい"), {"politeImperativeForm"});
    addVariant(variants, stem + rule.o + std::string("う"), {"volitionalSuggestiveForm"});
    addVariant(variants, stem + teSuffix + std::string("おく"), {"preparednessForm"});
    addVariant(variants, stem + teSuffix + std::string("ある"), {"completedAndRemainsForm"});
    addVariant(variants, stem + teSuffix + std::string("みる"), {"attemptForm"});
    addVariant(variants, stem + teSuffix + std::string("しまう"), {"emphatizedCompletedForm"});
    addVariant(variants, stem + teSuffix + std::string("いる"), {"presentContinuousForm"});
    addVariant(variants, stem + teSuffix + std::string("いない"), {"presentContinuousNegativeForm"});

    const auto teParts = splitLastUtf8Character(teSuffix);
    std::string accidentalSuffix;
    if (teParts.second == "て")
    {
        accidentalSuffix = teParts.first + "ちゃう";
    }
    else if (teParts.second == "で")
    {
        accidentalSuffix = teParts.first + "じゃう";
    }
    else
    {
        accidentalSuffix = teSuffix + "ちゃう";
    }
    addVariant(variants, stem + accidentalSuffix, {"accidentalForm"});
    addVariant(variants, stem + taSuffix + std::string("らしい"), {"pastPresumptiveForm"});

    return makeVariantList(std::move(variants));
}

std::vector<VariantDefinition> buildIrregularVariants(const std::string &base)
{
    VariantCollection variants;

    auto handleShared = [&](const std::vector<std::pair<std::string, std::initializer_list<const char *>>> &entries)
    {
        for (const auto &entry : entries)
        {
            addVariant(variants, entry.first, entry.second);
        }
    };

    if (base == "する")
    {
        handleShared({
            {"する", {"presentSimpleForm"}},
            {"しない", {"presentSimpleNegativeForm"}},
            {"します", {"presentPoliteForm"}},
            {"しません", {"presentNegativePoliteForm"}},
            {"した", {"pastSimpleForm"}},
            {"しなかった", {"pastSimpleNegativeForm"}},
            {"しませんでした", {"pastNegativePoliteForm"}},
            {"しました", {"pastPoliteForm"}},
            {"して", {"gerundForm"}},
            {"しなくて", {"gerundNegativeForm"}},
            {"しろ", {"imperativeForm"}},
            {"するな", {"imperativeNegativeForm"}},
            {"しよう", {"volitionalSuggestiveForm"}},
            {"させる", {"causativeForm"}},
            {"し", {"formalConjunctiveForm"}},
            {"しなさい", {"imperativePoliteForm"}},
            {"される", {"passiveForm"}},
        });
    }
    else if (base == "くる")
    {
        handleShared({
            {"くる", {"presentSimpleForm"}},
            {"こない", {"presentSimpleNegativeForm"}},
            {"きます", {"presentPoliteForm"}},
            {"きません", {"presentNegativePoliteForm"}},
            {"きた", {"pastSimpleForm"}},
            {"こなかった", {"pastSimpleNegativeForm"}},
            {"きませんでした", {"pastNegativePoliteForm"}},
            {"きました", {"pastPoliteForm"}},
            {"きて", {"gerundForm"}},
            {"こなくて", {"gerundNegativeForm"}},
            {"こい", {"imperativeForm"}},
            {"きなさい", {"imperativePoliteForm"}},
            {"くるな", {"imperativeNegativeForm"}},
            {"こよう", {"volitionalSuggestiveForm"}},
            {"こさせる", {"causativeForm"}},
            {"き", {"formalConjunctiveForm"}},
            {"こられる", {"passiveForm"}},
        });
    }
    else if (base == "ある")
    {
        handleShared({
            {"ある", {"presentSimpleForm"}},
            {"あり", {"formalConjunctiveForm"}},
            {"ない", {"presentSimpleNegativeForm"}},
            {"あります", {"presentPoliteForm"}},
            {"ありません", {"presentNegativePoliteForm"}},
            {"あった", {"pastSimpleForm"}},
            {"なかった", {"pastSimpleNegativeForm"}},
            {"ありませんでした", {"pastNegativePoliteForm"}},
            {"ありました", {"pastPoliteForm"}},
            {"あって", {"gerundForm"}},
            {"なくて", {"gerundNegativeForm"}},
            {"あれ", {"imperativeForm"}},
            {"あるな", {"imperativeNegativeForm"}},
            {"あろう", {"volitionalSuggestiveForm"}},
            {"あらせる", {"causativeForm"}},
            {"ありなさい", {"imperativePoliteForm"}},
            {"あられる", {"passiveForm"}},
        });
    }
    else
    {
        throw std::runtime_error("Unsupported irregular base " + base);
    }

    return makeVariantList(std::move(variants));
}

TEST(Stemmer, IchidanAllVariantsFromTables)
{
    const std::vector<std::string> bases{"食べる", "見る"};
    for (const auto &base : bases)
    {
        const auto variants = buildIchidanVariants(base);
        verifyVariants(base, variants, &StemmerUnderTest::ichidanPlainForms, &StemmerUnderTest::ichidanDetails);
    }
}

TEST(Stemmer, GodanAllVariantsAcrossEndings)
{
    const std::vector<std::string> bases{
        "書く", // く ending
        "泳ぐ", // ぐ ending
        "話す", // す ending
        "待つ", // つ ending
        "死ぬ", // ぬ ending
        "遊ぶ", // ぶ ending
        "読む", // む ending
        "走る", // る ending (godan)
        "買う", // う ending
        "行く"  // special te/ta handling
    };

    for (const auto &base : bases)
    {
        const auto variants = buildGodanVariants(base);
        verifyVariants(base, variants, &StemmerUnderTest::godanPlainForms, &StemmerUnderTest::godanDetails);
    }
}

TEST(Stemmer, IrregularAllVariants)
{
    const std::vector<std::string> bases{"する", "くる", "ある"};
    for (const auto &base : bases)
    {
        const auto variants = buildIrregularVariants(base);
        verifyVariants(base, variants, &StemmerUnderTest::irregularPlainForms, &StemmerUnderTest::irregularDetails);
    }
}

TEST(Stemmer, IchidanPlainForms)
{
    struct TestCase
    {
        std::string word;
        std::string base;
        std::string method;
    };

    const std::vector<TestCase> cases{{"食べます", "食べる", "presentPoliteForm"},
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
        EXPECT_TRUE(contains(ichidan, test.base))
            << "Expected ichidan base " << test.base << " not found for " << test.word;

        const auto details = stemmer.ichidanDetails();
        const auto *entry = findMatch(details, test.base);
        ASSERT_NE(entry, nullptr) << "Missing ichidan detail for base " << test.base;
        EXPECT_TRUE(contains(entry->matches, test.method)) //-V522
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

    const std::vector<TestCase> cases{{"書いた", "書く", "pastSimpleForm"},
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
        EXPECT_TRUE(contains(godan, test.base))
            << "Expected godan base " << test.base << " not found for " << test.word;

        const auto details = stemmer.godanDetails();
        const auto *entry = findMatch(details, test.base);
        ASSERT_NE(entry, nullptr) << "Missing godan detail for base " << test.base;
        EXPECT_TRUE(contains(entry->matches, test.method)) //-V522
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

    const std::vector<TestCase> cases{{"した", "する", "pastSimpleForm"},
                                      {"しない", "する", "presentSimpleNegativeForm"},
                                      {"こない", "くる", "presentSimpleNegativeForm"},
                                      {"あった", "ある", "pastSimpleForm"}};

    StemmerUnderTest stemmer;

    for (const auto &test : cases)
    {
        stemmer.word(test.word);
        const auto irregular = stemmer.irregularPlainForms();
        EXPECT_TRUE(contains(irregular, test.base))
            << "Expected irregular base " << test.base << " not found for " << test.word;

        const auto details = stemmer.irregularDetails();
        const auto *entry = findMatch(details, test.base);
        ASSERT_NE(entry, nullptr) << "Missing irregular detail for base " << test.base;
        EXPECT_TRUE(contains(entry->matches, test.method)) //-V522
            << "Expected irregular match " << test.method << " for word " << test.word;
    }
}

TEST(Stemmer, ContinuousFamilyForms)
{
    // The ～ている family beyond plain form: polite, past, and the speech
    // contractions that dominate subtitles (向いています was previously
    // unresolvable — the inventory stopped at ている).
    struct TestCase
    {
        std::string word;
        std::string base;
        std::string method;
        bool godan;
    };

    const std::vector<TestCase> cases{
        {"向いています", "向く", "presentContinuousPoliteForm", true},
        {"向いてる", "向く", "presentContinuousCasualForm", true},
        {"読んでいました", "読む", "pastContinuousPoliteForm", true},
        {"書いていた", "書く", "pastContinuousForm", true},
        {"待ってます", "待つ", "presentContinuousPoliteCasualForm", true},
        {"食べています", "食べる", "presentContinuousPoliteForm", false},
        {"見てた", "見る", "pastContinuousCasualForm", false},
        {"起きていません", "起きる", "presentContinuousNegativePoliteForm", false},
    };

    StemmerUnderTest stemmer;
    for (const auto &test : cases)
    {
        SCOPED_TRACE(test.word);
        stemmer.word(test.word);
        const auto forms = test.godan ? stemmer.godanPlainForms() : stemmer.ichidanPlainForms();
        EXPECT_TRUE(contains(forms, test.base)) << "Base " << test.base << " not found";

        const auto details = test.godan ? stemmer.godanDetails() : stemmer.ichidanDetails();
        const auto *entry = findMatch(details, test.base);
        ASSERT_NE(entry, nullptr);
        EXPECT_TRUE(contains(entry->matches, test.method)) << "Method " << test.method << " not recorded"; //-V522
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
