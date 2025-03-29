#include <algorithm>
#include <string>
#include <list>

#include "kana_proc.hpp"
#include "metrics/profiler.hpp"
#include <logger/log.hpp>
#include "nihongo/unicode_convert.hpp"

namespace KanaProc
{
  const std::list<char32_t> consonantList =
      {
          U'k',
          U'g',
          U's',
          U'z',
          U't',
          U'd',
          U'n',
          U'h',
          U'b',
          U'p',
          U'm',
          U'y',
          U'r',
          U'w',
          U'K',
          U'G',
          U'S',
          U'Z',
          U'T',
          U'D',
          U'N',
          U'H',
          U'B',
          U'P',
          U'M',
          U'Y',
          U'R',
          U'W',
          U'К',
          U'Г',
          U'С',
          U'З',
          U'Т',
          U'Д',
          U'Н',
          U'Х',
          U'Б',
          U'П',
          U'М',
          U'Р',
          U'В',
          U'к',
          U'г',
          U'с',
          U'з',
          U'т',
          U'д',
          U'н',
          U'х',
          U'б',
          U'п',
          U'м',
          U'р',
          U'в',
  };

  bool isJConsonant(const char32_t character)
  {
    return std::find(consonantList.begin(), consonantList.end(), character) != consonantList.end();
  }

  std::u32string addSokuonToHiragana(const std::u32string &input)
  {
    std::u32string result;
    for (auto const &c : input)
    {
      if (!isJConsonant(c))
      {
        result += c;
        continue;
      }

      if (c != input.back() && (isLatin(c) || isCyrillic(c)))
      {
        if (isJHiragana(input.at(std::distance(input.begin(), std::find(input.begin(), input.end(), c) + 1))))
        {
          result += U'っ';
        }
      }
      else
      {
        result += c;
      }
    }
    return result;
  }

  std::u32string addSokuonToKatakana(const std::u32string &input)
  {
    std::u32string result;
    for (auto const &c : input)
    {
      if (!isJConsonant(c))
      {
        result += c;
        continue;
      }

      if (c != input.back() && (isLatin(c) || isCyrillic(c)))
      {
        if (isJKatakana(input.at(std::distance(input.begin(), std::find(input.begin(), input.end(), c) + 1))))
        {
          result += U'ッ';
        }
      }
      else
      {
        result += c;
      }
    }
    return result;
  }

  std::u32string addSokuonToRomajiKiriji(const std::u32string &input)
  {
    RECORD_CALL();
    std::u32string result;
    for (auto it = input.begin(); it != input.end(); ++it)
    {
      if (*it == U'っ' || *it == U'ッ')
      {
        if (std::next(it) != input.end())
        {
          auto nextIt = std::next(it);
          auto romaji = toRomaji(std::u32string(1, *nextIt));
          if (!romaji.empty() && !isJPunctuation(romaji.at(0)) && !isLatinPunctuation(romaji.at(0)))
          {
            /*
              けっちゃく => ketchaku
              [t̚] before [t͡ɕ]
            */
            if ('c' == romaji[0])
            {
              result += U't';
            }
            else
              result += romaji[0];
          }
        }
        else
        {
          // FIXME: what to do here?
        }
      }
      else
      {
        result += *it;
      }
    }
    return result;
  }
}