#pragma once
#include <string>
#include <locale>
#include <codecvt>

enum class SearchErrorCode
{
    KanjiNotFound = 99000
};

enum class WordOrder
{
    Tategaki,
    Yokogaki
};

enum class Mode
{
    ReadingOnly,
    JapaneseOnly,
    CyrOnly,
    LatOnly,
    Any
};