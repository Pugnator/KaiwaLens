/**
 * @file blob_io.hh
 * @brief Bytes in and out for the engine tables (spec 038,
 * contracts/engine-tables.md): little-endian integers, no padding, read
 * back with every length checked, so a blob reads the same on Windows,
 * Linux and the Mac and a short or damaged one is refused, never trusted.
 */

#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace DictManagement::Blob
{
static_assert(std::endian::native == std::endian::little,
              "the engine tables are little-endian; a big-endian host would need byte swaps here");

/// Appends integers and arrays of them, as they lie in memory on a
/// little-endian host.
class Writer
{
  public:
    template <typename T> void value(T v)
    {
        static_assert(std::is_integral_v<T>);
        const auto at = bytes_.size();
        bytes_.resize(at + sizeof(T));
        std::memcpy(bytes_.data() + at, &v, sizeof(T));
    }

    template <typename T> void array(const std::vector<T> &values)
    {
        static_assert(std::is_integral_v<T>);
        const auto at = bytes_.size();
        bytes_.resize(at + values.size() * sizeof(T));
        if (!values.empty())
        {
            std::memcpy(bytes_.data() + at, values.data(), values.size() * sizeof(T));
        }
    }

    void text(std::string_view s)
    {
        bytes_.append(s);
    }

    std::string &bytes()
    {
        return bytes_;
    }

  private:
    std::string bytes_;
};

/// Reads what a Writer wrote; throws std::runtime_error when the blob ends
/// before a read, so a damaged blob is refused as a whole.
class Reader
{
  public:
    explicit Reader(std::string_view bytes) : bytes_(bytes)
    {
    }

    template <typename T> T value()
    {
        static_assert(std::is_integral_v<T>);
        need(sizeof(T));
        T v{};
        std::memcpy(&v, bytes_.data() + at_, sizeof(T));
        at_ += sizeof(T);
        return v;
    }

    template <typename T> std::vector<T> array(std::size_t count)
    {
        static_assert(std::is_integral_v<T>);
        if (count > bytes_.size() / sizeof(T))
        {
            throw std::runtime_error("engine table: an array longer than the blob");
        }
        need(count * sizeof(T));
        std::vector<T> out(count);
        if (count != 0)
        {
            std::memcpy(out.data(), bytes_.data() + at_, count * sizeof(T));
        }
        at_ += count * sizeof(T);
        return out;
    }

    std::string text(std::size_t count)
    {
        need(count);
        std::string out(bytes_.substr(at_, count));
        at_ += count;
        return out;
    }

    /// The four-byte tag a blob opens with.
    void expectMagic(std::string_view magic)
    {
        need(magic.size());
        if (bytes_.substr(at_, magic.size()) != magic)
        {
            throw std::runtime_error("engine table: not the blob it is named as");
        }
        at_ += magic.size();
    }

    bool atEnd() const
    {
        return at_ == bytes_.size();
    }

  private:
    void need(std::size_t n) const
    {
        if (n > bytes_.size() - at_)
        {
            throw std::runtime_error("engine table: the blob ends early");
        }
    }

    std::string_view bytes_;
    std::size_t at_ = 0;
};
} // namespace DictManagement::Blob
