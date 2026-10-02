/**
 * @file char_class_table.hh
 * @brief The character classes of char_classes.lua, read once into the
 *        arrays the analyser looks them up in (spec 034; AGENTS.md: the
 *        rule is Lua's, C++ only reads it).
 */
#pragma once

#include "kaiwa_api.hh"
#include "nihongo/grammar/lemmatizer.hh"

namespace Grammar
{
/// The table, read from the Lua module CharClasses on first use and kept
/// for the process; empty when the module could not be read (logged), and
/// the analyser then falls back to one codepoint at a time.
KAIWA_API const CharClasses &charClassTable();
} // namespace Grammar
