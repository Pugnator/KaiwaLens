/// @file prompt_linux.cc
/// @brief Messages that must be answered, on Linux (spec 026 T029).
///
/// The desktop's own dialog: zenity (GNOME, and most others have it), else
/// kdialog (KDE). Not an ImGui window of ours: the platform draws before
/// the application has loaded its fonts, and the message is in the
/// interface language - Russian or Japanese would come out as boxes. The
/// text also goes to stderr, always, and only there when there is neither
/// tool nor a display; a question nobody can answer is answered "no".

#include "kaiwa/platform/prompt.hh"
#include "linux_internal.hh"

#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <spawn.h>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <vector>

#include "logger/log.hpp"

extern char **environ;

namespace Kaiwa::Platform
{

namespace
{
/// @p name on PATH, or "".
std::string onPath(const char *name)
{
    const char *path = Linux::environment("PATH");
    const std::string all = path != nullptr ? path : "/usr/bin:/bin";
    std::size_t start = 0;
    while (start <= all.size())
    {
        const std::size_t end = std::min(all.find(':', start), all.size());
        const std::string candidate = all.substr(start, end - start) + "/" + name;
        struct stat st{};
        if (end > start && ::stat(candidate.c_str(), &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & 0111) != 0)
        {
            return candidate;
        }
        start = end + 1;
    }
    return {};
}

bool haveDisplay()
{
    const char *x = Linux::environment("DISPLAY");
    const char *wayland = Linux::environment("WAYLAND_DISPLAY");
    return (x != nullptr && *x != '\0') || (wayland != nullptr && *wayland != '\0');
}

/// Run @p argv, wait for it; its exit status, or -1 when it did not start.
int32_t run(const std::vector<std::string> &argv)
{
    std::vector<char *> args;
    for (const auto &a : argv)
    {
        args.push_back(const_cast<char *>(a.c_str()));
    }
    args.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawn(&pid, args[0], nullptr, nullptr, args.data(), environ) != 0)
    {
        return -1;
    }
    int32_t status = 0;
    if (::waitpid(pid, &status, 0) != pid || !WIFEXITED(status))
    {
        return -1;
    }
    return WEXITSTATUS(status);
}

/// Show the dialog; its exit status (0 = OK/Yes), or -1 with none shown.
int32_t dialog(const std::string &title, const std::string &text, Prompt::Kind kind, bool question)
{
    if (!haveDisplay())
    {
        return -1;
    }
    if (const std::string zenity = onPath("zenity"); !zenity.empty())
    {
        const char *mode = question                        ? "--question"
                           : kind == Prompt::Kind::Error   ? "--error"
                           : kind == Prompt::Kind::Warning ? "--warning"
                                                           : "--info";
        return run({zenity, mode, "--no-markup", "--width=420", "--title=" + title, "--text=" + text});
    }
    if (const std::string kdialog = onPath("kdialog"); !kdialog.empty())
    {
        const char *mode = question                        ? "--yesno"
                           : kind == Prompt::Kind::Error   ? "--error"
                           : kind == Prompt::Kind::Warning ? "--sorry"
                                                           : "--msgbox";
        return run({kdialog, "--title", title, mode, text});
    }
    return -1;
}
} // namespace

namespace Prompt
{
void tell(const std::string &title, const std::string &text, Kind kind, GLFWwindow *)
{
    (void)std::fprintf(stderr, "%s: %s\n", title.c_str(), text.c_str());
    if (dialog(title, text, kind, false) < 0)
    {
        LOG_INFO("Prompt: no dialog could be shown; the message went to stderr\n");
    }
}

bool askYesNo(const std::string &title, const std::string &text, Kind kind, GLFWwindow *)
{
    (void)std::fprintf(stderr, "%s: %s\n", title.c_str(), text.c_str());
    const int32_t status = dialog(title, text, kind, true);
    if (status < 0)
    {
        LOG_INFO("Prompt: no dialog could be shown for a question; taken as \"no\"\n");
        return false;
    }
    return status == 0;
}
} // namespace Prompt

ServiceChoice Linux::promptChoice()
{
    if (!onPath("zenity").empty())
    {
        return {"Prompt", "zenity", ServiceState::Ready, {}};
    }
    if (!onPath("kdialog").empty())
    {
        return {"Prompt", "kdialog", ServiceState::Ready, {}};
    }
    return {"Prompt", "stderr", ServiceState::Unavailable,
            "neither zenity nor kdialog is installed: messages go to stderr and questions are answered no"};
}

} // namespace Kaiwa::Platform
