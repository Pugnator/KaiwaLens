/// @file icon_embedded.hpp
/// @brief The application's icon, built into its binary (spec 026 T029):
/// each application defines the table through cmake/embedded_icons.cmake.
#pragma once

#include <cstddef>

namespace Kaiwa::Platform::Icon
{

struct EmbeddedIcon
{
    int size;                  ///< width and height
    const unsigned char *rgba; ///< size * size * 4 bytes, top row first
};

extern const EmbeddedIcon kEmbeddedIcons[];
extern const std::size_t kEmbeddedIconCount;

} // namespace Kaiwa::Platform::Icon
