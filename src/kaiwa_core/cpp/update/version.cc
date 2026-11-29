/**
 * @file version.cc
 * @brief Reading and ordering versions (update/version.hh).
 */
#include "update/version.hh"

#include <charconv>

namespace Update
{
namespace
{

constexpr std::string_view kDev = "-dev";

/// A run of digits at the front of @p text, taken off it. Nothing when there
/// is none or it does not fit: "99999999999" is not a version, not 0.
std::optional<std::uint32_t> takeNumber(std::string_view &text)
{
    std::uint32_t value = 0;
    const char *first = text.data();
    const char *last = text.data() + text.size();
    const auto [end, error] = std::from_chars(first, last, value);
    if (error != std::errc{} || end == first)
    {
        return std::nullopt;
    }
    text.remove_prefix(static_cast<std::size_t>(end - first));
    return value;
}

bool takePrefix(std::string_view &text, std::string_view prefix)
{
    if (!text.starts_with(prefix))
    {
        return false;
    }
    text.remove_prefix(prefix.size());
    return true;
}

template <class T> std::int32_t order(const T &a, const T &b)
{
    return a < b ? -1 : (b < a ? 1 : 0);
}

} // namespace

std::optional<Version> parseVersion(std::string_view text)
{
    Version v;
    for (std::size_t i = 0; i < v.numbers.size(); ++i)
    {
        const auto number = takeNumber(text);
        if (!number)
        {
            return std::nullopt;
        }
        v.numbers[i] = *number;
        if (i + 1 < v.numbers.size() && !takePrefix(text, "."))
        {
            if (i == 0)
            {
                return std::nullopt; // a bare number is not a version
            }
            break;
        }
    }

    const bool beta = takePrefix(text, "-beta.");
    if (beta || takePrefix(text, "-rc."))
    {
        const auto k = takeNumber(text);
        if (!k)
        {
            return std::nullopt;
        }
        v.stage = beta ? Version::Stage::Beta : Version::Stage::ReleaseCandidate;
        v.stageNumber = *k;
    }
    v.dev = takePrefix(text, kDev);
    if (!text.empty())
    {
        return std::nullopt;
    }
    return v;
}

std::int32_t compareVersions(const Version &a, const Version &b)
{
    if (const auto c = order(a.numbers, b.numbers); c != 0)
    {
        return c;
    }
    if (const auto c = order(a.stage, b.stage); c != 0)
    {
        return c;
    }
    if (const auto c = order(a.stageNumber, b.stageNumber); c != 0)
    {
        return c;
    }
    // A dev build comes before the version it is being built towards.
    return order(!a.dev, !b.dev);
}

std::int32_t compareVersions(std::string_view a, std::string_view b)
{
    const auto x = parseVersion(a);
    const auto y = parseVersion(b);
    if (x && y)
    {
        return compareVersions(*x, *y);
    }
    return order(x.has_value(), y.has_value());
}

bool isDevVersion(std::string_view text)
{
    const auto v = parseVersion(text);
    return v && v->dev;
}

std::string withoutDev(std::string_view text)
{
    if (isDevVersion(text))
    {
        text.remove_suffix(kDev.size());
    }
    return std::string(text);
}

} // namespace Update
