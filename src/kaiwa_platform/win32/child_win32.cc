/// @file child_win32.cc
/// @brief A child with pipes on Windows (spec 065, W1): CreateProcessW with
/// anonymous pipes on its standard input and output, as child_posix.cc does
/// with posix_spawn.
///
/// - Only the child's two pipe ends (and standard error, when this process
///   has one) are inherited, named in a PROC_THREAD_ATTRIBUTE_HANDLE_LIST:
///   with bInheritHandles alone, every inheritable handle of this process
///   would go too, including another Child's pipe started at the same
///   moment on another thread, and that child would then never see its
///   input end.
/// - No console window (CREATE_NO_WINDOW): kaiwa_app has no console, and a
///   console program it starts would otherwise open one.
/// - The pipes are bytes. Audio passes through unchanged; only readLine
///   treats "\r\n" as a line end.

#include "kaiwa/platform/child.hh"
#include "win32_internal.hh"

#include <cstdint>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

namespace
{
std::string g_lastError;

void closeHandle(HANDLE &handle)
{
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE)
    {
        CloseHandle(handle);
    }
    handle = nullptr;
}

/// What GetLastError() said, in words, for lastError().
std::string errorText(DWORD code)
{
    wchar_t *text = nullptr;
    const DWORD length =
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, code, 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    std::string message = length > 0 ? Win32::narrow(std::wstring_view(text, length)) : std::string();
    LocalFree(text);
    while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == ' '))
    {
        message.pop_back();
    }
    return message + " (error " + std::to_string(code) + ")";
}

/// @p arg as the C runtime's command-line parser reads it back into argv:
/// quoted when it has a space, tab or quote, and backslashes doubled only
/// where they come before a quote. A model path with spaces, or one ending
/// in a backslash, arrives intact.
std::wstring quoted(const std::wstring &arg)
{
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos)
    {
        return arg;
    }
    std::wstring out = L"\"";
    for (auto at = arg.begin();; ++at)
    {
        std::size_t backslashes = 0;
        while (at != arg.end() && *at == L'\\')
        {
            ++at;
            ++backslashes;
        }
        if (at == arg.end())
        {
            out.append(backslashes * 2, L'\\'); // before the closing quote
            break;
        }
        if (*at == L'"')
        {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
        }
        else
        {
            out.append(backslashes, L'\\');
            out.push_back(*at);
        }
    }
    out.push_back(L'"');
    return out;
}
} // namespace

struct Child::Impl
{
    HANDLE process = nullptr;
    HANDLE in = nullptr;  ///< our end of the child's standard input
    HANDLE out = nullptr; ///< our end of the child's standard output
    std::string pending;
    bool waited = false;
    DWORD status = 0;
};

Child::Child(std::unique_ptr<Impl> impl) : impl_(std::move(impl))
{
}

std::unique_ptr<Child> Child::start(const std::string &path, const std::vector<std::string> &args)
{
    SECURITY_ATTRIBUTES inheritable = {sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE childIn = nullptr;
    HANDLE ourIn = nullptr;
    HANDLE ourOut = nullptr;
    HANDLE childOut = nullptr;
    HANDLE childErr = nullptr;
    const auto giveUp = [&](DWORD code)
    {
        g_lastError = errorText(code);
        for (HANDLE *handle : {&childIn, &ourIn, &ourOut, &childOut, &childErr})
        {
            closeHandle(*handle);
        }
        return nullptr;
    };
    // 64 KB each way, as a Linux pipe has, rather than Windows' 4 KB: audio
    // at 32 KB a second then crosses in a few writes, not dozens.
    constexpr DWORD kPipeBytes = 64 * 1024;
    if (!CreatePipe(&childIn, &ourIn, &inheritable, kPipeBytes) ||
        !CreatePipe(&ourOut, &childOut, &inheritable, kPipeBytes))
    {
        return giveUp(GetLastError());
    }
    // Our ends stay here.
    SetHandleInformation(ourIn, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(ourOut, HANDLE_FLAG_INHERIT, 0);

    // Standard error goes where ours goes, when there is somewhere: a
    // developer running kaiwa_cli sees the helper's complaints. kaiwa_app has
    // none, and the child's is then closed.
    const HANDLE ourErr = GetStdHandle(STD_ERROR_HANDLE);
    if (ourErr != nullptr && ourErr != INVALID_HANDLE_VALUE)
    {
        DuplicateHandle(GetCurrentProcess(), ourErr, GetCurrentProcess(), &childErr, 0, TRUE, DUPLICATE_SAME_ACCESS);
    }

    std::vector<HANDLE> inherited = {childIn, childOut};
    if (childErr != nullptr)
    {
        inherited.push_back(childErr);
    }
    SIZE_T attributesSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributesSize);
    std::vector<std::uint8_t> attributesBuffer(attributesSize);
    auto *attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributesBuffer.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributesSize))
    {
        return giveUp(GetLastError());
    }
    if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited.data(),
                                   inherited.size() * sizeof(HANDLE), nullptr, nullptr))
    {
        const DWORD code = GetLastError();
        DeleteProcThreadAttributeList(attributes);
        return giveUp(code);
    }

    STARTUPINFOEXW startup = {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = childIn;
    startup.StartupInfo.hStdOutput = childOut;
    startup.StartupInfo.hStdError = childErr;
    startup.lpAttributeList = attributes;

    const std::wstring program = Win32::widen(path);
    std::wstring commandLine = quoted(program);
    for (const auto &arg : args)
    {
        commandLine += L' ';
        commandLine += quoted(Win32::widen(arg));
    }

    PROCESS_INFORMATION info = {};
    // The program by its path, as posix_spawn takes it: no search of PATH,
    // and no other program of the same name found first.
    const BOOL started =
        CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
                       CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &info);
    const DWORD code = started ? ERROR_SUCCESS : GetLastError();
    DeleteProcThreadAttributeList(attributes);
    // The child has its own copies now; ours would keep its input open and
    // its output from ever ending.
    closeHandle(childIn);
    closeHandle(childOut);
    closeHandle(childErr);
    if (!started)
    {
        return giveUp(code);
    }
    CloseHandle(info.hThread);
    auto impl = std::make_unique<Impl>();
    impl->process = info.hProcess;
    impl->in = ourIn;
    impl->out = ourOut;
    g_lastError.clear();
    return std::unique_ptr<Child>(new Child(std::move(impl)));
}

std::string Child::lastError()
{
    return g_lastError;
}

Child::~Child()
{
    // Its input ends first, which ends a well-behaved program; a second to go
    // on its own, then it is ended. Our end of its output closes last, so a
    // reader still blocked on it is released by the program's exit rather
    // than by a handle closed under it.
    closeInput();
    if (!impl_->waited && WaitForSingleObject(impl_->process, 1000) == WAIT_TIMEOUT)
    {
        TerminateProcess(impl_->process, 1);
        WaitForSingleObject(impl_->process, INFINITE);
    }
    closeHandle(impl_->out);
    closeHandle(impl_->process);
}

bool Child::write(const void *data, std::size_t size)
{
    const char *bytes = static_cast<const char *>(data);
    while (size > 0)
    {
        if (impl_->in == nullptr)
        {
            return false;
        }
        const DWORD chunk = size > 0x10000000 ? 0x10000000 : static_cast<DWORD>(size);
        DWORD wrote = 0;
        if (!WriteFile(impl_->in, bytes, chunk, &wrote, nullptr))
        {
            return false; // ERROR_NO_DATA / ERROR_BROKEN_PIPE: it has gone
        }
        bytes += wrote;
        size -= wrote;
    }
    return true;
}

void Child::closeInput()
{
    closeHandle(impl_->in);
}

bool Child::readLine(std::string &line)
{
    const auto take = [&](std::size_t end, std::size_t skip)
    {
        line = impl_->pending.substr(0, end);
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        impl_->pending.erase(0, end + skip);
    };
    while (true)
    {
        const auto newline = impl_->pending.find('\n');
        if (newline != std::string::npos)
        {
            take(newline, 1);
            return true;
        }
        if (impl_->out == nullptr)
        {
            return false;
        }
        char block[4096];
        DWORD got = 0;
        if (!ReadFile(impl_->out, block, sizeof(block), &got, nullptr) || got == 0)
        {
            // ERROR_BROKEN_PIPE: every writer has closed, the output is over.
            closeHandle(impl_->out);
            if (!impl_->pending.empty())
            {
                take(impl_->pending.size(), 0); // an unfinished last line is still a line
                return true;
            }
            return false;
        }
        impl_->pending.append(block, got);
    }
}

int Child::wait()
{
    if (!impl_->waited)
    {
        WaitForSingleObject(impl_->process, INFINITE);
        GetExitCodeProcess(impl_->process, &impl_->status);
        impl_->waited = true;
    }
    return static_cast<int>(impl_->status);
}

} // namespace Kaiwa::Platform
