#include <base_dict_compiler.hpp>

corpus_file_open_error::corpus_file_open_error(const std::string &what_arg)
{
    if (what_arg.empty())
    {
        what_ = "Empty error";
        return;
    }
    what_ = what_arg;
}

corpus_file_open_error::corpus_file_open_error(const char *what_arg)
{
    if (!what_arg)
    {
        what_ = "Empty error";
        return;
    }
    what_ = what_arg;
}