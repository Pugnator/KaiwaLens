#pragma once
#include <string_view>
#include <locale>
#include <codecvt>
#include <charconv>
#include <format>

#include "nihongo/unicode_convert.hpp"

class String32
{
  private:
    std::u32string data_;
    mutable std::string utf8_cache_;

  public:
    using iterator = std::u32string::iterator;
    using const_iterator = std::u32string::const_iterator;

    String32(const std::u32string &u32_str) : data_(u32_str)
    {
    }
    String32(const std::string &utf8_str)
    {
        std::u32string result;
        UnicodeConvert::fromUTF8(utf8_str, result);
        data_ = result;
    }

    friend std::ostream &operator<<(std::ostream &os, const String32 &s)
    {
        return os << static_cast<std::string>(s);
    }

    explicit operator std::string() const
    {
        return UnicodeConvert::toUTF8(data_);
    }

    operator std::u32string() const
    {
        return data_;
    }

    const std::u32string &toUTF32() const
    {
        return data_;
    }

    size_t size() const
    {
        return data_.size();
    }

    // Check if the string is empty
    bool empty() const
    {
        return data_.empty();
    }

    // Clear the string content
    void clear()
    {
        data_.clear();
    }

    // Append another string
    String32 &append(const String32 &other)
    {
        data_.append(other.data_);
        return *this;
    }

    // Access individual characters
    char32_t &operator[](size_t idx)
    {
        return data_[idx];
    }

    const char32_t &operator[](size_t idx) const
    {
        return data_[idx];
    }

    // Iterators

    iterator begin()
    {
        return data_.begin();
    }

    const_iterator begin() const
    {
        return data_.begin();
    }

    iterator end()
    {
        return data_.end();
    }

    const_iterator end() const
    {
        return data_.end();
    }

    const char *c_str() const
    {
        if (utf8_cache_.empty())
        {
            utf8_cache_ = UnicodeConvert::toUTF8(data_);
        }
        return utf8_cache_.c_str();
    }
};

template <> struct std::formatter<String32>
{
    // Parses the format string (you can add customization if needed)
    constexpr auto parse(std::format_parse_context &ctx)
    {
        return ctx.begin(); // Simplest implementation: no special formatting
    }

    // Formats the String32 object
    template <typename FormatContext> auto format(const String32 &s32, FormatContext &ctx)
    {
        // Convert the String32 to a standard UTF-8 string for formatting
        std::string utf8Str = static_cast<std::string>(s32);
        return std::formatter<std::string>().format(utf8Str, ctx);
    }
};