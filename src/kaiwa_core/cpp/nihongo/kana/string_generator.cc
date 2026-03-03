#include "kana_proc.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

#include <string_view>

namespace KanaProc
{

  static const std::vector<std::u32string> katakanaList = {
      U"ヤ",
      U"ユ",
      U"ヨ",
      U"カ",
      U"キ",
      U"ク",
      U"ケ",
      U"コ",
      U"サ",
      U"シ",
      U"ス",
      U"セ",
      U"ソ",
      U"タ",
      U"チ",
      U"ツ",
      U"テ",
      U"ト",
      U"ナ",
      U"ニ",
      U"ヌ",
      U"ネ",
      U"ノ",
      U"ハ",
      U"ヒ",
      U"フ",
      U"ヘ",
      U"ホ",
      U"マ",
      U"ミ",
      U"ム",
      U"メ",
      U"モ",
      U"ラ",
      U"リ",
      U"ル",
      U"レ",
      U"ロ",
      U"ガ",
      U"ギ",
      U"グ",
      U"ゲ",
      U"ゴ",
      U"ザ",
      U"ジ",
      U"ズ",
      U"ゼ",
      U"ゾ",
      U"ダ",
      U"ヂ",
      U"ヅ",
      U"デ",
      U"ド",
      U"バ",
      U"ビ",
      U"ブ",
      U"ベ",
      U"ボ",
      U"パ",
      U"ピ",
      U"プ",
      U"ペ",
      U"ポ",
      U"ワ",
      U"ヲ",
      U"ア",
      U"イ",
      U"ウ",
      U"エ",
      U"オ",
      U"ン",
  };

  static const std::vector<std::u32string> hiraganaList = {
      U"や",
      U"ゆ",
      U"よ",
      U"か",
      U"き",
      U"く",
      U"け",
      U"こ",
      U"さ",
      U"し",
      U"す",
      U"せ",
      U"そ",
      U"た",
      U"ち",
      U"つ",
      U"て",
      U"と",
      U"な",
      U"んあ"
      U"に",
      U"んい"
      U"ぬ",
      U"んう"
      U"ね",
      U"んえ"
      U"の",
      U"んお",
      U"は",
      U"ひ",
      U"ふ",
      U"へ",
      U"ほ",
      U"ま",
      U"み",
      U"む",
      U"め",
      U"も",
      U"ら",
      U"り",
      U"る",
      U"れ",
      U"ろ",
      U"が",
      U"ぎ",
      U"ぐ",
      U"げ",
      U"ご",
      U"ざ",
      U"じ",
      U"ず",
      U"ぜ",
      U"ぞ",
      U"だ",
      U"ぢ",
      U"づ",
      U"で",
      U"ど",
      U"ば",
      U"び",
      U"ぶ",
      U"べ",
      U"ぼ",
      U"ぱ",
      U"ぴ",
      U"ぷ",
      U"ぺ",
      U"ぽ",
      U"わ",
      U"を",
      U"あ",
      U"い",
      U"う",
      U"え",
      U"お",
      U"ん",
  };

  static std::u32string generateKanaString32(unsigned len, float hiraganaPercentage)
  {
    if (!len || hiraganaPercentage < 0.0f || hiraganaPercentage > 1.0f)
    {
      LOG_DEBUG("Invalid arguments");
      return std::u32string();
    }

    std::vector<std::u32string> hiraganaChars;
    std::vector<std::u32string> katakanaChars;

    for (const auto &pair : hiraganaList)
    {
      hiraganaChars.push_back(pair);
    }
    for (const auto &pair : katakanaList)
    {
      katakanaChars.push_back(pair);
    }

    std::random_device rd;
    std::mt19937 gen(rd());

    std::u32string lastChar;

    auto hiraganaCount = static_cast<unsigned>(len * hiraganaPercentage);
    unsigned katakanaCount = len - hiraganaCount;

    auto getRandomChar = [&](const std::vector<std::u32string> &chars, std::u32string_view lastChar)
    {
      while (true)
      {
        std::uniform_int_distribution<> dis(0, chars.size() - 1);
        std::u32string newChar = chars[dis(gen)];
        if (newChar != lastChar)
        {
          return newChar;
        }
      }
    };

    std::u32string result;
    for (unsigned i = 0; i < len; ++i)
    {
      if (i < hiraganaCount)
      {
        lastChar = getRandomChar(hiraganaChars, lastChar);
        result += lastChar;
      }
      else
      {
        lastChar = getRandomChar(katakanaChars, lastChar);
        result += lastChar;
      }
    }

    return result;
  }

  std::string generateKanaString(unsigned len, float hiraganaPercentage, float difficulty)
  {
    return std::string();
  }

  std::string generateKanaString(unsigned len, float hiraganaPercentage)
  {
    return _U8(generateKanaString32(len, hiraganaPercentage));
  }

  std::string generateRomajiString(unsigned len)
  {
    return toRomaji(generateKanaString(len, 1.0f));
  }

  std::string generateKirijiString(unsigned len)
  {
    return toKiriji(generateKanaString(len, 1.0f));
  }
}