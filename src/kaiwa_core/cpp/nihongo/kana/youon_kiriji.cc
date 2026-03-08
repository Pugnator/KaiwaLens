#include <string>
#include <unordered_map>
#include "kana_proc.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"
namespace KanaProc
{

  const std::unordered_map<std::pair<char32_t, char32_t>, std::u32string, PairHash> kirijiKatakanaYouon = {

      {{U'ビ', U'ャ'}, U"бя"},
      {{U'ビ', U'ュ'}, U"бю"},
      {{U'ビ', U'ョ'}, U"бё"},
      {{U'ピ', U'ャ'}, U"пя"},
      {{U'ピ', U'ュ'}, U"пю"},
      {{U'ピ', U'ョ'}, U"пё"},
      {{U'キ', U'ャ'}, U"кя"},
      {{U'キ', U'ュ'}, U"кю"},
      {{U'キ', U'ョ'}, U"кё"},
      {{U'シ', U'ャ'}, U"ся"},
      {{U'シ', U'ュ'}, U"сю"},
      {{U'シ', U'ョ'}, U"сё"},
      {{U'チ', U'ャ'}, U"тя"},
      {{U'チ', U'ュ'}, U"тю"},
      {{U'チ', U'ョ'}, U"тё"},
      {{U'ニ', U'ャ'}, U"ня"},
      {{U'ン', U'ヤ'}, U"нъя"},
      {{U'ニ', U'ュ'}, U"ню"},
      {{U'ン', U'ユ'}, U"нъю"},
      {{U'ニ', U'ョ'}, U"нё"},
      {{U'ン', U'ヨ'}, U"нъё"},
      {{U'ヒ', U'ャ'}, U"хя"},
      {{U'ヒ', U'ュ'}, U"хю"},
      {{U'ヒ', U'ョ'}, U"хё"},
      {{U'ミ', U'ャ'}, U"мя"},
      {{U'ミ', U'ュ'}, U"мю"},
      {{U'ミ', U'ョ'}, U"мё"},
      {{U'リ', U'ャ'}, U"ря"},
      {{U'リ', U'ュ'}, U"рю"},
      {{U'リ', U'ョ'}, U"рё"},
      {{U'ギ', U'ャ'}, U"гя"},
      {{U'ギ', U'ュ'}, U"гю"},
      {{U'ギ', U'ョ'}, U"гё"},
      {{U'ジ', U'ャ'}, U"дзя"},
      {{U'ジ', U'ュ'}, U"дзю"},
      {{U'ジ', U'ョ'}, U"дзё"},
      {{U'ヂ', U'ャ'}, U"дзя"},
      {{U'ヂ', U'ュ'}, U"дзю"},
      {{U'ヂ', U'ョ'}, U"дзё"},
  };

  const std::unordered_map<std::pair<char32_t, char32_t>, std::u32string, PairHash> kirijiHiraganaYouon = {

      {{U'ゔ', U'ぁ'}, U"ва"},
      {{U'ゔ', U'ぃ'}, U"ви"},
      {{U'ゔ', U'ぇ'}, U"ве"},
      {{U'ゔ', U'ぉ'}, U"во"},
      {{U'ゔ', U'ゃ'}, U"вя"},
      {{U'ゔ', U'ゅ'}, U"вю"},
      {{U'ゔ', U'ょ'}, U"вё"},
      {{U'び', U'ゃ'}, U"бя"},
      {{U'び', U'ゅ'}, U"бю"},
      {{U'び', U'ょ'}, U"бё"},
      {{U'ぴ', U'ゃ'}, U"пя"},
      {{U'ぴ', U'ゅ'}, U"пю"},
      {{U'ぴ', U'ょ'}, U"пё"},
      {{U'き', U'ゃ'}, U"кя"},
      {{U'き', U'ゅ'}, U"кю"},
      {{U'き', U'ょ'}, U"кё"},
      {{U'し', U'ゃ'}, U"ся"},
      {{U'し', U'ゅ'}, U"сю"},
      {{U'し', U'ょ'}, U"сё"},
      {{U'ち', U'ゃ'}, U"тя"},
      {{U'ち', U'ゅ'}, U"тю"},
      {{U'ち', U'ょ'}, U"тё"},
      {{U'に', U'ゃ'}, U"ня"},
      {{U'ん', U'や'}, U"нъя"},
      {{U'に', U'ゅ'}, U"ню"},
      {{U'ん', U'ゆ'}, U"нъю"},
      {{U'に', U'ょ'}, U"нё"},
      {{U'ん', U'よ'}, U"нъё"},
      {{U'り', U'ゃ'}, U"ря"},
      {{U'り', U'ゅ'}, U"рю"},
      {{U'り', U'ょ'}, U"рё"},
      {{U'ひ', U'ゃ'}, U"хя"},
      {{U'ひ', U'ゅ'}, U"хю"},
      {{U'ひ', U'ょ'}, U"хё"},
      {{U'み', U'ゃ'}, U"мя"},
      {{U'み', U'ゅ'}, U"мю"},
      {{U'み', U'ょ'}, U"мё"},
      {{U'ぎ', U'ゃ'}, U"гя"},
      {{U'ぎ', U'ゅ'}, U"гю"},
      {{U'ぎ', U'ょ'}, U"гё"},
      {{U'ざ', U'ぁ'}, U"дза"},
      {{U'じ', U'ゃ'}, U"дзя"},
      {{U'じ', U'ゅ'}, U"дзю"},
      {{U'じ', U'ょ'}, U"дзё"},
      {{U'ぢ', U'ゃ'}, U"дзя"},
      {{U'ぢ', U'ゅ'}, U"дзю"},
      {{U'ぢ', U'ょ'}, U"дзё"},
  };

  std::u32string handleYouonKiriji(const std::u32string &input)
  {
    std::u32string result;
    char32_t lastChar = 0;

    auto replacements = mergeMaps(kirijiKatakanaYouon, kirijiHiraganaYouon);

    for (auto const &c : input)
    {
      if (auto replacement = replacements.find({lastChar, c});
          replacement != replacements.end())
      {
        result.pop_back(); // Remove the previous character
        result += replacement->second;
      }
      else
      {
        result += c;
      }
      lastChar = c;
    }
    return result;
  }
} // namespace KanaProc