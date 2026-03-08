#include <string>
#include <unordered_map>
#include "kana_proc.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"
namespace KanaProc
{
  const std::unordered_map<std::pair<char32_t, char32_t>, std::u32string, PairHash> romajiKatakanaYouon = {
      {{U'ジ', U'ャ'}, U"ja"},
      {{U'ジ', U'ュ'}, U"ju"},
      {{U'ジ', U'ョ'}, U"jo"},
      {{U'ジ', U'ェ'}, U"je"},
      {{U'シ', U'ャ'}, U"sha"},
      {{U'チ', U'ャ'}, U"cha"},
      {{U'ツ', U'ャ'}, U"tsa"},
      {{U'キ', U'ャ'}, U"kya"},
      {{U'キ', U'ュ'}, U"kyu"},
      {{U'キ', U'ョ'}, U"kyo"},
      {{U'シ', U'ャ'}, U"sha"},
      {{U'シ', U'ュ'}, U"shu"},
      {{U'シ', U'ョ'}, U"sho"},
      {{U'チ', U'ャ'}, U"cha"},
      {{U'チ', U'ュ'}, U"chu"},
      {{U'チ', U'ョ'}, U"cho"},
      {{U'ニ', U'ャ'}, U"nya"},
      {{U'ン', U'ヤ'}, U"n'ya"},
      {{U'ニ', U'ュ'}, U"nyu"},
      {{U'ン', U'ユ'}, U"n'yu"},
      {{U'ニ', U'ョ'}, U"nyo"},
      {{U'ン', U'ヨ'}, U"n'yo"},
      {{U'ヒ', U'ャ'}, U"hya"},
      {{U'ヒ', U'ュ'}, U"hyu"},
      {{U'ヒ', U'ョ'}, U"hyo"},
      {{U'ミ', U'ャ'}, U"mya"},
      {{U'ミ', U'ュ'}, U"myu"},
      {{U'ミ', U'ョ'}, U"myo"},
      {{U'リ', U'ャ'}, U"rya"},
      {{U'リ', U'ュ'}, U"ryu"},
      {{U'リ', U'ョ'}, U"ryo"},
      {{U'ギ', U'ャ'}, U"gya"},
      {{U'ギ', U'ュ'}, U"gyu"},
      {{U'ギ', U'ョ'}, U"gyo"},
      {{U'ビ', U'ャ'}, U"bya"},
      {{U'ビ', U'ュ'}, U"byu"},
      {{U'ビ', U'ョ'}, U"byo"},
      {{U'ピ', U'ャ'}, U"pya"},
      {{U'ピ', U'ュ'}, U"pyu"},
      {{U'ピ', U'ョ'}, U"pyo"},
      {{U'ヴ', U'ァ'}, U"va"},
      {{U'ヴ', U'ィ'}, U"vi"},
      {{U'ヴ', U'ェ'}, U"ve"},
      {{U'ヴ', U'ォ'}, U"vo"},
      {{U'ヴ', U'ャ'}, U"vya"},
      {{U'ヴ', U'ュ'}, U"vyu"},
      {{U'ヴ', U'ョ'}, U"vyo"},
      {{U'ジ', U'ェ'}, U"je"},
      {{U'ジ', U'ェ'}, U"je"},
      {{U'ジ', U'ェ'}, U"je"},
      {{U'ジ', U'ェ'}, U"je"},
      {{U'ギ', U'ェ'}, U"gye"},
      {{U'ギ', U'ェ'}, U"gye"},
      {{U'ギ', U'ェ'}, U"gye"},
      {{U'ギ', U'ェ'}, U"gye"},
      {{U'ビ', U'ェ'}, U"bye"},
      {{U'ビ', U'ェ'}, U"bye"},
      {{U'ビ', U'ェ'}, U"bye"},
      {{U'ビ', U'ェ'}, U"bye"},
      {{U'ピ', U'ェ'}, U"pye"},
      {{U'ピ', U'ェ'}, U"pye"},
      {{U'ピ', U'ェ'}, U"pye"},
      {{U'ピ', U'ェ'}, U"pye"},
      {{U'シ', U'ェ'}, U"she"},
      {{U'チ', U'ェ'}, U"che"},
      {{U'ツ', U'ェ'}, U"tse"},
      {{U'キ', U'ェ'}, U"kye"}};

  const std::unordered_map<std::pair<char32_t, char32_t>, std::u32string, PairHash> romajiHiraganaYouon = {
      {{U'き', U'ゃ'}, U"kya"},
      {{U'き', U'ゅ'}, U"kyu"},
      {{U'き', U'ょ'}, U"kyo"},
      {{U'し', U'ゃ'}, U"sha"},
      {{U'し', U'ゅ'}, U"shu"},
      {{U'し', U'ょ'}, U"sho"},
      {{U'ち', U'ゃ'}, U"cha"},
      {{U'ち', U'ゅ'}, U"chu"},
      {{U'ち', U'ょ'}, U"cho"},
      {{U'に', U'ゃ'}, U"nya"},
      {{U'ん', U'や'}, U"n'ya"},
      {{U'に', U'ゅ'}, U"nyu"},
      {{U'ん', U'ゆ'}, U"n'yu"},
      {{U'に', U'ょ'}, U"nyo"},
      {{U'ん', U'よ'}, U"n'yo"},
      {{U'ひ', U'ゃ'}, U"hya"},
      {{U'ひ', U'ゅ'}, U"hyu"},
      {{U'ひ', U'ょ'}, U"hyo"},
      {{U'み', U'ゃ'}, U"mya"},
      {{U'み', U'ゅ'}, U"myu"},
      {{U'み', U'ょ'}, U"myo"},
      {{U'り', U'ゃ'}, U"rya"},
      {{U'り', U'ゅ'}, U"ryu"},
      {{U'り', U'ょ'}, U"ryo"},
      {{U'ぎ', U'ゃ'}, U"gya"},
      {{U'ぎ', U'ゅ'}, U"gyu"},
      {{U'ぎ', U'ょ'}, U"gyo"},
      {{U'び', U'ゃ'}, U"bya"},
      {{U'び', U'ゅ'}, U"byu"},
      {{U'び', U'ょ'}, U"byo"},
      {{U'ぴ', U'ゃ'}, U"pya"},
      {{U'ぴ', U'ゅ'}, U"pyu"},
      {{U'ぴ', U'ょ'}, U"pyo"},
      {{U'し', U'ぁ'}, U"sha"},
      {{U'ち', U'ぁ'}, U"cha"},
      {{U'つ', U'ぁ'}, U"tsa"},
      {{U'じ', U'ゃ'}, U"ja"},
      {{U'じ', U'ゅ'}, U"ju"},
      {{U'じ', U'ょ'}, U"jo"},
      {{U'じ', U'ぇ'}, U"je"}};

  std::u32string handleYouonRomaji(const std::u32string &input)
  {
    std::u32string result;
    char32_t lastChar = 0;

    auto replacements = mergeMaps(romajiKatakanaYouon, romajiHiraganaYouon);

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