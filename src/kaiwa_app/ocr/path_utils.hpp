#pragma once
/// @file path_utils.hpp
/// @brief UTF-8 aware filesystem path construction.

#include <filesystem>
#include <string>

namespace Kaiwa::OCR
{

    /// Build a filesystem path from a UTF-8 encoded string.
    ///
    /// On Windows the narrow-character file APIs interpret paths in the active
    /// ANSI code page, so a UTF-8 path with non-ASCII characters — the default
    /// install root lives under the user profile directory — resolves to the
    /// wrong name and the file is reported missing. Widening explicitly keeps
    /// such paths usable.
    std::filesystem::path pathFromUtf8(const std::string &utf8);

} // namespace Kaiwa::OCR
