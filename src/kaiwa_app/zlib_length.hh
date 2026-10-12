#pragma once
#include <cstddef>
#include <type_traits>
namespace Kaiwa::Compression
{
/// zlib uses unsigned long: 32 bits on Windows, 64 on LP64 systems.
/// Avoid a redundant cast where its length is already size_t (strict GCC).
template <typename T> constexpr T length(std::size_t bytes)
{
    if constexpr (std::is_same_v<T, std::size_t>)
    {
        return bytes;
    }
    else
    {
        return static_cast<T>(bytes);
    }
}
} // namespace Kaiwa::Compression
