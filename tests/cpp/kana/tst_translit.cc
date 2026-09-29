#include <string>
#include <stdexcept>
#include <kaiwalens.hh>
#include "gtest/gtest.h"

using namespace KanaProc;

namespace
{
TEST(Transliteration, Sakuon)
{
    std::u32string tokyoJ(U"とうきょう");
    std::u32string tokyoE(U"toukyou");
    std::u32string resultTokyo(fromRomaji(tokyoE));
    EXPECT_EQ(resultTokyo, tokyoJ);
    std::u32string mottoJ(U"もっと");
    std::u32string mottoE(U"motto");
    std::u32string chottoJ(U"ちょっと");
    std::u32string chottoE(U"chotto");

    std::u32string resultMotto(fromRomaji(mottoE));
    std::u32string resultChotto(fromRomaji(chottoE));
    EXPECT_EQ(resultMotto, mottoJ);
    EXPECT_EQ(resultChotto, chottoJ);
}

TEST(Transliteration, Chouon)
{
    std::u32string okaaE(U"oka:");
    std::u32string resultOkaa(fromRomaji(okaaE));
    std::u32string okaaJ(U"おかあ");
    EXPECT_EQ(resultOkaa, okaaJ);

    std::u32string ohayouE(U"ohayo:");
    std::u32string resultOhayou(fromRomaji(ohayouE));
    std::u32string ohayouJ(U"おはよう");
    EXPECT_EQ(resultOhayou, ohayouJ);
}

TEST(Transliteration, InvalidInput)
{
    std::u32string invalid(U"123456");
    std::u32string result(fromRomaji(invalid));
    EXPECT_EQ(result, invalid);
}

TEST(Transliteration, toRomaji)
{
    std::u32string test(U"いろはにほへと");
    std::u32string expected(U"irohanihoheto");
    EXPECT_EQ(toRomaji(test), expected);

    std::u32string test2(U"いろはにほへと");
    std::u32string expected2(U"irohanihoheto");
    EXPECT_EQ(toRomaji(test2), expected2);

    char32_t test3[] = U"いろはにほへと";
    std::u32string expected3(U"irohanihoheto");
    EXPECT_EQ(toRomaji(test3), expected3);

    char32_t test4[] = U"irohanihoheto";
    std::u32string expected4(U"irohanihoheto");
    EXPECT_EQ(toRomaji(test4), expected4);
}

TEST(Transliteration, toKiriji)
{
    std::u32string test(U"いろはにほへと");
    std::u32string expected(U"ироханихохэто");
    EXPECT_EQ(toKiriji(test), expected);

    std::u32string test2(U"いろはにほへと");
    std::u32string expected2(U"ироханихохэто");
    EXPECT_EQ(toKiriji(test2), expected2);

    std::u32string test3(U"ироханихохэто");
    std::u32string expected3(U"ироханихохэто");
    EXPECT_EQ(toKiriji(test3), expected3);
}

TEST(Transliteration, fromKiriji)
{
    std::u32string test(U"ироханихохэто");
    std::u32string expected(U"いろはにほへと");
    EXPECT_EQ(fromKiriji(test, KanaProc::KanaType::Hiragana), expected);

    std::u32string test2(U"いろはにほへと");
    std::u32string expected2(U"いろはにほへと");
    EXPECT_EQ(fromKiriji(test2, KanaProc::KanaType::Hiragana), expected2);
}

TEST(Transliteration, FromRomajiUppercase)
{
    std::u32string input(U"OHAYŌ");
    std::u32string expected(U"おはよう");
    EXPECT_EQ(fromRomaji(input), expected);
}

TEST(Transliteration, FromKirijiUppercase)
{
    std::u32string input(U"ИРОХАНИХОХЭТО");
    std::u32string expected(U"いろはにほへと");
    EXPECT_EQ(fromKiriji(input, KanaProc::KanaType::Hiragana), expected);
}

TEST(Transliteration, SokuonUsesCurrentPosition)
{
    EXPECT_EQ(addSokuonToHiragana(U"kこk"), U"っこk");
    EXPECT_EQ(addSokuonToHiragana(U"k!kこ"), U"k!っこ");
    EXPECT_EQ(addSokuonToKatakana(U"kコk"), U"ッコk");
}

TEST(Transliteration, KatakanaNBeforeVowel)
{
    EXPECT_EQ(toRomaji(U"コンア"), U"kon'a");
    EXPECT_EQ(fromRomaji(U"kon'a", KanaProc::KanaType::Katakana), U"コンア");
    EXPECT_EQ(toRomaji(U"コンヤ"), U"kon'ya");
    EXPECT_EQ(fromRomaji(U"kon'ya", KanaProc::KanaType::Katakana), U"コンヤ");
    EXPECT_EQ(toKiriji(U"コンア"), U"конъа");
    EXPECT_EQ(fromKiriji(U"конъа", KanaProc::KanaType::Katakana), U"コンア");
    EXPECT_EQ(toKiriji(U"コンヤ"), U"конъя");
    EXPECT_EQ(fromKiriji(U"конъя", KanaProc::KanaType::Katakana), U"コンヤ");
    EXPECT_EQ(fromKiriji(U"канъа"), U"かんあ");
}

TEST(Transliteration, FromKirijiHandlesMixedText)
{
    EXPECT_EQ(fromKiriji(U"2мотто"), U"2もっと");
    EXPECT_EQ(fromKiriji(U"A-мотто", KanaProc::KanaType::Katakana), U"A-モット");
}

TEST(Transliteration, PreserveExistingRomanAndCyrillicText)
{
    EXPECT_EQ(toRomaji(U"book と コーヒー"), U"book to kōhī");
    EXPECT_EQ(toKiriji(U"тоо もっと"), U"тоо мотто");
}

TEST(Transliteration, RejectUnsupportedRomanization)
{
    bool rejected = false;
    try
    {
        (void)toRomaji(U"し", KanaProc::RomanizationType::KunreiShiki);
    }
    catch (const std::invalid_argument &)
    {
        rejected = true;
    }
    EXPECT_TRUE(rejected);
}

} // namespace
