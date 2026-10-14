/// @file child.hh
/// @brief A program started with pipes on its standard input and output
/// (spec 065): the speech helper, which is sent audio and answers in lines.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

class Child
{
  public:
    /// Start @p path with @p args. Null with lastError() when it could not
    /// be started.
    [[nodiscard]] static std::unique_ptr<Child> start(const std::string &path, const std::vector<std::string> &args);

    /// Why the last start failed.
    [[nodiscard]] static std::string lastError();

    /// Closes the pipes and ends the program if it is still running, waiting
    /// for it for a second first.
    ~Child();
    Child(const Child &) = delete;
    Child &operator=(const Child &) = delete;

    /// Write all of @p data to the program's input. False when it has gone.
    [[nodiscard]] bool write(const void *data, std::size_t size);

    /// No more input: the program sees the end of its standard input.
    void closeInput();

    /// The next line of the program's output, without its line end. Blocks;
    /// false when the output has ended.
    [[nodiscard]] bool readLine(std::string &line);

    /// Wait for the program to end and give its exit status (-1 if it was
    /// killed by a signal).
    int wait();

  private:
    struct Impl;
    explicit Child(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace Kaiwa::Platform
