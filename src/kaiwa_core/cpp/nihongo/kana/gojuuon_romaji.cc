#include "dict_search.hpp"
#include "kana_proc.hpp"
#include "nihongo/nihongo.hpp"
#include <algorithm>

namespace KanaProc
{
const substitution_map romajiCapital = {
    {U"エー", U"A"}, {U"ビー", U"B"},   {U"シー", U"C"}, {U"ディー", U"D"}, {U"イー", U"E"},       {U"エフ", U"F"},
    {U"ジー", U"G"}, {U"エイチ", U"H"}, {U"アイ", U"I"}, {U"ジェー", U"J"}, {U"ケー", U"K"},       {U"エル", U"L"},
    {U"エム", U"M"}, {U"エヌ", U"N"},   {U"オー", U"O"}, {U"ピー", U"P"},   {U"キュー", U"Q"},     {U"アール", U"R"},
    {U"エス", U"S"}, {U"ティー", U"T"}, {U"ユー", U"U"}, {U"ヴイ", U"V"},   {U"ダブリュー", U"W"}, {U"エックス", U"X"},
    {U"ワイ", U"Y"}, {U"ゼット", U"Z"}};

const substitution_map romajiKatakanaVowels = {
    {U"ア", U"a"}, {U"イ", U"i"}, {U"ウ", U"u"}, {U"エ", U"e"}, {U"オ", U"o"}, {U"ン", U"n"},
};

const substitution_map romajiHiraganaVowels = {
    {U"あ", U"a"}, {U"い", U"i"}, {U"う", U"u"}, {U"え", U"e"}, {U"お", U"o"}, {U"ん", U"n"},

};

const substitution_map romajiKatakanaKomoji = {
    {U"ァ", U"a"}, {U"ィ", U"i"},  {U"ゥ", U"u"},  {U"ェ", U"e"},
    {U"ォ", U"o"}, {U"ャ", U"ya"}, {U"ュ", U"yu"}, {U"ョ", U"yo"},
};

const substitution_map romajiHiraganaKomoji = {
    {U"ぁ", U"a"}, {U"ぃ", U"i"},  {U"ぅ", U"u"},  {U"ぇ", U"e"},
    {U"ぉ", U"o"}, {U"ゃ", U"ya"}, {U"ゅ", U"yu"}, {U"ょ", U"yo"},
};

const substitution_map romajiKatakanaConsonantPhonemes = {
    {U"ヤ", U"ya"},  {U"ユ", U"yu"},  {U"ヨ", U"yo"},  {U"カ", U"ka"}, {U"キ", U"ki"}, {U"ク", U"ku"}, {U"ケ", U"ke"},
    {U"コ", U"ko"},  {U"サ", U"sa"},  {U"シ", U"shi"}, {U"ス", U"su"}, {U"セ", U"se"}, {U"ソ", U"so"}, {U"タ", U"ta"},
    {U"チ", U"chi"}, {U"ツ", U"tsu"}, {U"テ", U"te"},  {U"ト", U"to"}, {U"ナ", U"na"}, {U"ニ", U"ni"}, {U"ヌ", U"nu"},
    {U"ネ", U"ne"},  {U"ノ", U"no"},  {U"ハ", U"ha"},  {U"ヒ", U"hi"}, {U"フ", U"fu"}, {U"ヘ", U"he"}, {U"ホ", U"ho"},
    {U"マ", U"ma"},  {U"ミ", U"mi"},  {U"ム", U"mu"},  {U"メ", U"me"}, {U"モ", U"mo"}, {U"ラ", U"ra"}, {U"リ", U"ri"},
    {U"ル", U"ru"},  {U"レ", U"re"},  {U"ロ", U"ro"},  {U"ガ", U"ga"}, {U"ギ", U"gi"}, {U"グ", U"gu"}, {U"ゲ", U"ge"},
    {U"ゴ", U"go"},  {U"ザ", U"za"},  {U"ジ", U"ji"},  {U"ズ", U"zu"}, {U"ゼ", U"ze"}, {U"ゾ", U"zo"}, {U"ダ", U"da"},
    {U"ヂ", U"ji"},  {U"ヅ", U"zu"},  {U"デ", U"de"},  {U"ド", U"do"}, {U"バ", U"ba"}, {U"ビ", U"bi"}, {U"ブ", U"bu"},
    {U"ベ", U"be"},  {U"ボ", U"bo"},  {U"パ", U"pa"},  {U"ピ", U"pi"}, {U"プ", U"pu"}, {U"ペ", U"pe"}, {U"ポ", U"po"},
    {U"ワ", U"wa"},  {U"ヲ", U"wo"}};

const substitution_map romajiHiraganaConsonantPhonemes = {
    {U"や", U"ya"}, {U"ゆ", U"yu"},    {U"よ", U"yo"},  {U"か", U"ka"},    {U"き", U"ki"}, {U"く", U"ku"},
    {U"け", U"ke"}, {U"こ", U"ko"},    {U"さ", U"sa"},  {U"し", U"shi"},   {U"す", U"su"}, {U"せ", U"se"},
    {U"そ", U"so"}, {U"た", U"ta"},    {U"ち", U"chi"}, {U"つ", U"tsu"},   {U"て", U"te"}, {U"と", U"to"},
    {U"な", U"na"}, {U"んあ", U"n'a"}, {U"に", U"ni"},  {U"んい", U"n'i"}, {U"ぬ", U"nu"}, {U"んう", U"n'u"},
    {U"ね", U"ne"}, {U"んえ", U"n'e"}, {U"の", U"no"},  {U"んお", U"n'o"}, {U"は", U"ha"}, {U"ひ", U"hi"},
    {U"ふ", U"fu"}, {U"へ", U"he"},    {U"ほ", U"ho"},  {U"ま", U"ma"},    {U"み", U"mi"}, {U"む", U"mu"},
    {U"め", U"me"}, {U"も", U"mo"},    {U"ら", U"ra"},  {U"り", U"ri"},    {U"る", U"ru"}, {U"れ", U"re"},
    {U"ろ", U"ro"}, {U"が", U"ga"},    {U"ぎ", U"gi"},  {U"ぐ", U"gu"},    {U"げ", U"ge"}, {U"ご", U"go"},
    {U"ざ", U"za"}, {U"じ", U"ji"},    {U"ず", U"zu"},  {U"ぜ", U"ze"},    {U"ぞ", U"zo"}, {U"だ", U"da"},
    {U"ぢ", U"ji"}, {U"づ", U"zu"},    {U"で", U"de"},  {U"ど", U"do"},    {U"ば", U"ba"}, {U"び", U"bi"},
    {U"ぶ", U"bu"}, {U"べ", U"be"},    {U"ぼ", U"bo"},  {U"ぱ", U"pa"},    {U"ぴ", U"pi"}, {U"ぷ", U"pu"},
    {U"ぺ", U"pe"}, {U"ぽ", U"po"},    {U"わ", U"wa"},  {U"を", U"wo"}};

} // namespace KanaProc