#include <base_dict_compiler.hh>

corpus_file_open_error::corpus_file_open_error(std::string_view what_arg)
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