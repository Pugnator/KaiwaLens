/// @file child_win32.cc
/// @brief A child with pipes on Windows: not built yet (spec 065, owner
/// decision D6: macOS first). It says so; Watch then runs without hearing.

#include "kaiwa/platform/child.hh"

namespace Kaiwa::Platform
{

struct Child::Impl
{
};

Child::Child(std::unique_ptr<Impl> impl) : impl_(std::move(impl))
{
}

std::unique_ptr<Child> Child::start(const std::string &, const std::vector<std::string> &)
{
    return nullptr;
}

std::string Child::lastError()
{
    return "a program with pipes is not built on Windows yet";
}

Child::~Child() = default;

bool Child::write(const void *, std::size_t)
{
    return false;
}

void Child::closeInput()
{
}

bool Child::readLine(std::string &)
{
    return false;
}

int Child::wait()
{
    return -1;
}

} // namespace Kaiwa::Platform
