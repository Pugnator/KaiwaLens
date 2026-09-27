#pragma once
#include <exception>
#include <string>

// Destructors have been implicitly noexcept since C++11, and the dynamic
// exception specification these carried (`throw()`) was removed from the
// language in C++17. GCC tolerated it; clang rejects it outright on a
// defaulted destructor — "exception specification is not available until
// end of class definition" — which is what stopped the Android build with
// the NDK's default toolchain (#370).

struct LexError : public std::exception
{
    explicit LexError(const std::string &input) : message(input)
    {
    }
    ~LexError() override = default;
    const char *what() const noexcept final
    {
        return message.c_str();
    }
    std::string message;
};

struct SQLerror : public std::exception
{
    explicit SQLerror(const std::string &input) : message(input)
    {
    }
    ~SQLerror() override = default;
    const char *what() const noexcept final
    {
        return message.c_str();
    }
    std::string message;
};

class XMLerror : public std::exception
{
  public:
    explicit XMLerror(const std::string &input) : message(input)
    {
    }
    ~XMLerror() override = default;
    const char *what() const noexcept final
    {
        return message.c_str();
    }
    std::string message;
};
