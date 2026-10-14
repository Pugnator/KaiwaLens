/**
 * @file tst_download_file.cc
 * @brief Update::downloadFile — the game's installer fetch (#370 redesign).
 *
 * Exercised against a one-shot localhost HTTP server (the bundled curl
 * has file:// disabled): the transfer, the .part discipline, the SHA256
 * rename gate and the failure paths are the same code the real https
 * path runs.
 */
#include "gtest/gtest.h"

#include <cstdint>
#include <update/update_checker.hh>
#include <update/model_updater.hh>

#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using SockLen = int32_t;
inline void sendText(SOCKET s, const std::string &text)
{
    send(s, text.c_str(), static_cast<int32_t>(text.size()), 0);
}
#else
// The same one-shot server on POSIX sockets (spec 026): a socket is a file
// descriptor, closesocket is close, and there is no WSAStartup.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int32_t;
using SockLen = socklen_t;
constexpr SOCKET INVALID_SOCKET = -1;
inline int32_t closesocket(SOCKET s)
{
    return close(s);
}
inline void sendText(SOCKET s, const std::string &text)
{
    send(s, text.c_str(), text.size(), 0);
}
#endif

#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

namespace
{
/// SHA256 of exactly "kaiwa update download test payload".
constexpr const char *kPayload = "kaiwa update download test payload";
constexpr const char *kPayloadSha = "afa397a1ae356883bbd00c684d7caf3d62dafcb261c5b397d3964a2305b612fb";

std::filesystem::path scratchDir()
{
    return std::filesystem::temp_directory_path() / ("kaiwa-dl-test-" + std::to_string(std::random_device{}()));
}

/// Serve exactly one HTTP response on an ephemeral port, then close.
/// Returns the port; joins via the returned thread.
struct OneShotServer
{
    SOCKET listener = INVALID_SOCKET;
    int32_t port = 0;
    std::thread worker;

    explicit OneShotServer(std::string response)
    {
#ifdef _WIN32
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
        listener = socket(AF_INET, SOCK_STREAM, 0);
        if (listener == INVALID_SOCKET)
        {
            ADD_FAILURE() << "socket() failed; no server to download from";
            return;
        }
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        SockLen len = sizeof(addr);
        if (bind(listener, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
            getsockname(listener, reinterpret_cast<sockaddr *>(&addr), &len) != 0 || listen(listener, 1) != 0)
        {
            ADD_FAILURE() << "cannot listen on a loopback port";
            closesocket(listener);
            listener = INVALID_SOCKET;
            return;
        }
        port = ntohs(addr.sin_port);
        worker = std::thread(
            [this, response = std::move(response)]
            {
                const SOCKET client = accept(listener, nullptr, nullptr);
                if (client != INVALID_SOCKET)
                {
                    char request[2048];
                    recv(client, request, sizeof(request), 0); // one read is enough for a GET
                    sendText(client, response);
                    closesocket(client);
                }
            });
    }

    ~OneShotServer()
    {
        if (worker.joinable())
        {
            worker.join();
        }
        if (listener != INVALID_SOCKET)
        {
            closesocket(listener);
        }
    }

    std::string url() const
    {
        return "http://127.0.0.1:" + std::to_string(port) + "/installer.exe";
    }
};

std::string httpOk(const std::string &body)
{
    return "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
}
} // namespace

TEST(UpdateDownload, FetchesVerifiesAndRenamesOnlyThen)
{
    const auto dir = scratchDir();
    OneShotServer server(httpOk(kPayload));

    const auto dest = dir / "staged" / "installer.exe";
    int32_t lastPercent = -2;
    const std::string error =
        Update::downloadFile(server.url(), dest.string(), kPayloadSha, [&](int32_t p) { lastPercent = p; });
    EXPECT_TRUE(error.empty()) << error;
    ASSERT_TRUE(std::filesystem::exists(dest)) << "the verified file takes the real name";
    EXPECT_FALSE(std::filesystem::exists(dest.string() + ".part")) << "no litter";
    EXPECT_TRUE(Update::verifyFileSha256(dest.string(), kPayloadSha));
    EXPECT_NE(lastPercent, -2) << "progress was reported";

    std::filesystem::remove_all(dir);
}

TEST(UpdateDownload, AChecksumMismatchLeavesNothingBehind)
{
    const auto dir = scratchDir();
    OneShotServer server(httpOk(std::string(kPayload) + " tampered"));

    const auto dest = dir / "installer.exe";
    const std::string error = Update::downloadFile(server.url(), dest.string(), kPayloadSha, nullptr);
    EXPECT_FALSE(error.empty()) << "a wrong hash must be an error, loudly";
    EXPECT_FALSE(std::filesystem::exists(dest)) << "the dest name only ever holds a VERIFIED file";
    EXPECT_FALSE(std::filesystem::exists(dest.string() + ".part")) << "and the partial is cleaned up";

    std::filesystem::remove_all(dir);
}

TEST(UpdateDownload, AServerErrorFailsPolitely)
{
    const auto dir = scratchDir();
    OneShotServer server("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");

    const auto dest = dir / "installer.exe";
    const std::string error = Update::downloadFile(server.url(), dest.string(), kPayloadSha, nullptr);
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(std::filesystem::exists(dest));
    EXPECT_FALSE(std::filesystem::exists(dest.string() + ".part")) << "an empty .part is not kept";
    std::filesystem::remove_all(dir);
}

// ──────────────────────────────────────────────────────────────────────
// Resuming (spec 017 T014, T015): what a dropped line left is continued,
// and never trusted past the checksum.
// ──────────────────────────────────────────────────────────────────────
namespace
{
/// Serves kPayload to up to @p connections requests, one after another,
/// answering "Range: bytes=N-" with 206 and the rest of the payload -
/// unless told to ignore ranges, as some servers do. Records the Range of
/// each request, "" for none.
struct RangeServer
{
    SOCKET listener = INVALID_SOCKET;
    int32_t port = 0;
    std::thread worker;
    std::vector<std::string> ranges;
    std::mutex mutex;

    RangeServer(int32_t connections, bool ignoreRanges, std::size_t truncateAt = std::string::npos)
    {
#ifdef _WIN32
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
        listener = socket(AF_INET, SOCK_STREAM, 0);
        if (listener == INVALID_SOCKET)
        {
            ADD_FAILURE() << "socket() failed; no server to download from";
            return;
        }
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        SockLen len = sizeof(addr);
        if (bind(listener, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
            getsockname(listener, reinterpret_cast<sockaddr *>(&addr), &len) != 0 || listen(listener, 4) != 0)
        {
            ADD_FAILURE() << "cannot listen on a loopback port";
            closesocket(listener);
            listener = INVALID_SOCKET;
            return;
        }
        port = ntohs(addr.sin_port);
        worker = std::thread(
            [this, connections, ignoreRanges, truncateAt]
            {
                const std::string payload = kPayload;
                for (int32_t i = 0; i < connections; ++i)
                {
                    const SOCKET client = accept(listener, nullptr, nullptr);
                    if (client == INVALID_SOCKET)
                    {
                        return; // shut down before every connection came
                    }
                    char buffer[2048] = {};
                    const auto got = recv(client, buffer, sizeof(buffer) - 1, 0);
                    const std::string request(buffer, got > 0 ? static_cast<std::size_t>(got) : 0);
                    std::size_t from = 0;
                    std::string range;
                    if (const auto at = request.find("Range: bytes="); at != std::string::npos)
                    {
                        range = request.substr(at + 13, request.find('-', at + 13) - (at + 13));
                        from = std::stoul(range); // unsigned long: size_t on Linux, narrower on Windows
                    }
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        ranges.push_back(range);
                    }
                    std::string response;
                    if (!range.empty() && !ignoreRanges)
                    {
                        const std::string body = payload.substr(from);
                        response = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + std::to_string(from) +
                                   "-" + std::to_string(payload.size() - 1) + "/" + std::to_string(payload.size()) +
                                   "\r\nContent-Length: " + std::to_string(body.size()) +
                                   "\r\nConnection: close\r\n\r\n" + body;
                    }
                    else
                    {
                        // The whole file; with truncateAt, the line drops
                        // part-way through, after the headers promised more.
                        const std::string body =
                            truncateAt == std::string::npos ? payload : payload.substr(0, truncateAt);
                        response = "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(payload.size()) +
                                   "\r\nConnection: close\r\n\r\n" + body;
                    }
                    sendText(client, response);
                    closesocket(client);
                }
            });
    }

    ~RangeServer()
    {
        // Unblocks an accept still waiting for a connection that never came.
#ifdef _WIN32
        shutdown(listener, SD_BOTH);
#else
        shutdown(listener, SHUT_RDWR);
#endif
        closesocket(listener);
        if (worker.joinable())
        {
            worker.join();
        }
    }

    std::string url() const
    {
        return "http://127.0.0.1:" + std::to_string(port) + "/installer.exe";
    }

    std::vector<std::string> seen()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return ranges;
    }
};

void writeFile(const std::filesystem::path &path, const std::string &bytes)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << bytes;
}
} // namespace

TEST(UpdateDownload, ADroppedLineKeepsWhatArrived)
{
    const auto dir = scratchDir();
    const auto dest = dir / "installer.exe";
    {
        RangeServer server(1, false, 20);
        const std::string error = Update::downloadFile(server.url(), dest.string(), kPayloadSha, nullptr);
        EXPECT_FALSE(error.empty()) << "a transfer cut short is a failure";
    }
    EXPECT_FALSE(std::filesystem::exists(dest));
    ASSERT_TRUE(std::filesystem::exists(dest.string() + ".part")) << "what arrived is kept for the next attempt";
    EXPECT_EQ(std::filesystem::file_size(dest.string() + ".part"), 20u);
    std::filesystem::remove_all(dir);
}

TEST(UpdateDownload, TheNextAttemptResumesWhereTheLineDropped)
{
    const auto dir = scratchDir();
    const auto dest = dir / "installer.exe";
    writeFile(dest.string() + ".part", std::string(kPayload).substr(0, 20));

    RangeServer server(1, false);
    int32_t lastPercent = -2;
    const std::string error =
        Update::downloadFile(server.url(), dest.string(), kPayloadSha, [&](int32_t p) { lastPercent = p; });
    EXPECT_TRUE(error.empty()) << error;
    ASSERT_EQ(server.seen(), std::vector<std::string>{"20"}) << "one request, for the rest only";
    EXPECT_TRUE(Update::verifyFileSha256(dest.string(), kPayloadSha)) << "the resumed file passes the checksum gate";
    EXPECT_FALSE(std::filesystem::exists(dest.string() + ".part"));
    EXPECT_EQ(lastPercent, 100) << "progress counts the bytes already on disk";
    std::filesystem::remove_all(dir);
}

TEST(UpdateDownload, AStalePartIsRefusedAndTheFileFetchedWhole)
{
    // Another build's bytes under the same name - 0.70.42 was published
    // twice. Continued, they fail the checksum; the whole file follows.
    const auto dir = scratchDir();
    const auto dest = dir / "installer.exe";
    writeFile(dest.string() + ".part", std::string(20, 'x'));

    RangeServer server(2, false);
    const std::string error = Update::downloadFile(server.url(), dest.string(), kPayloadSha, nullptr);
    EXPECT_TRUE(error.empty()) << error;
    EXPECT_EQ(server.seen(), (std::vector<std::string>{"20", ""})) << "resumed, refused, then fetched from zero";
    EXPECT_TRUE(Update::verifyFileSha256(dest.string(), kPayloadSha));
    std::filesystem::remove_all(dir);
}

TEST(UpdateCheck, TheManifestsSizeIsReadThoughItIsANumber)
{
    // What tools/release_upload.cmd publishes, field for field. size_bytes is a
    // JSON number, which the flat parser used to skip; the staging-folder
    // check (T017) needs it.
    const std::string manifest = "{\n    \"version\":  \"9.9.9\",\n"
                                 "    \"url\":  \"https://kaiwalens.org/downloads/KaiwaLensInstaller-9.9.9.exe\",\n"
                                 "    \"sha256\":  \"f0357e2d\",\n    \"size_bytes\":  39648659,\n"
                                 "    \"min_version\":  \"0.0.0\",\n    \"notes\":  \"\",\n"
                                 "    \"released\":  \"2026-09-28T18:49:45\"\n}";
    OneShotServer server(httpOk(manifest));
    const Update::UpdateInfo info = Update::checkForUpdate("0.70.42", server.url());
    EXPECT_TRUE(info.error.empty()) << info.error;
    EXPECT_EQ(info.version, "9.9.9");
    EXPECT_EQ(info.sizeBytes, 39648659u);
    EXPECT_TRUE(info.updateAvailable);
}

TEST(UpdateDownload, AServerThatIgnoresRangesStartsOver)
{
    const auto dir = scratchDir();
    const auto dest = dir / "installer.exe";
    writeFile(dest.string() + ".part", std::string(kPayload).substr(0, 20));

    RangeServer server(2, true);
    const std::string error = Update::downloadFile(server.url(), dest.string(), kPayloadSha, nullptr);
    EXPECT_TRUE(error.empty()) << error;
    EXPECT_EQ(server.seen(), (std::vector<std::string>{"20", ""}));
    EXPECT_TRUE(Update::verifyFileSha256(dest.string(), kPayloadSha))
        << "a full body is never appended to what was already there";
    std::filesystem::remove_all(dir);
}
