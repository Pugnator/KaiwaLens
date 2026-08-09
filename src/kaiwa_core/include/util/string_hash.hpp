#pragma once

#include <functional>
#include <string>
#include <string_view>

/**
 * @brief Transparent hash functor for std::string-keyed unordered containers.
 *
 * Enables heterogeneous lookup with std::string_view / const char* without
 * constructing a temporary std::string.  Use together with std::equal_to<>:
 *
 *   std::unordered_map<std::string, V, StringHash, std::equal_to<>>
 *   std::unordered_set<std::string, StringHash, std::equal_to<>>
 */
struct StringHash
{
    using is_transparent = void;
    std::size_t operator()(std::string_view sv) const noexcept
    {
        return std::hash<std::string_view>{}(sv);
    }
};

/**
 * @brief Transparent hash functor for std::u32string-keyed unordered containers.
 */
struct U32StringHash
{
    using is_transparent = void;
    std::size_t operator()(std::u32string_view sv) const noexcept
    {
        return std::hash<std::u32string_view>{}(sv);
    }
};
