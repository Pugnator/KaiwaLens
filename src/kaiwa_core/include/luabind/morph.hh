/**
 * @file morph.hh
 * @brief The analyser the Lua `Morph` table answers from, for C++ callers.
 */
#pragma once

#include "kaiwa_api.hh"

namespace Grammar
{
class Lemmatizer;
}

namespace LuaScripting
{
/// The process's analyser (spec 038): on the shared corpus connection, with
/// the stemmer as its fallback for a surface UniDic lacks. `Morph` answers
/// from it, and so does kaiwa_cli analyze, so the two never read different
/// tables. Same threading contract as the stemmer.
KAIWA_API Grammar::Lemmatizer &sharedLemmatizer();
} // namespace LuaScripting
