#pragma once
#include <string>

struct LexError : public std::exception
{
    explicit LexError(const std::string &input) : message(input) {};
    ~LexError() throw() override = default;
    const char *what() const throw() final
    {
        return message.c_str();
    }
    std::string message;
};

struct SQLerror : public std::exception
{
    explicit SQLerror(const std::string &input) : message(input) {};
    ~SQLerror() throw() override = default;
    const char *what() const throw() final
    {
        return message.c_str();
    }
    std::string message;
};

class XMLerror : public std::exception
{
  public:
    explicit XMLerror(const std::string &input) : message(input) {};
    ~XMLerror() throw() override = default;
    const char *what() const throw() final
    {
        return message.c_str();
    }
    std::string message;
};