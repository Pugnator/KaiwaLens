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

#include <update/update_checker.hpp>
#include <update/model_updater.hpp>

#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using SockLen = int;
inline void sendText(SOCKET s, const std::string &text)
{
    send(s, text.c_str(), static_cast<int>(text.size()), 0);
}
#else
// The same one-shot server on POSIX sockets (spec 026): a socket is a file
// descriptor, closesocket is close, and there is no WSAStartup.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
using SockLen = socklen_t;
constexpr SOCKET INVALID_SOCKET = -1;
inline int closesocket(SOCKET s)
{
    return close(s);
}
inline void sendText(SOCKET s, const std::string &text)
{
    send(s, text.c_str(), text.size(), 0);
}
#endif

#include <filesystem>
#include <random>
#include <thread>

namespace
{
/// SHA256 of exactly "kotoba update download test payload".
constexpr const char *kPayload = "kotoba update download test payload";
constexpr const char *kPayloadSha = "cfc7eaef857dc15a7bce2751b9a6b7c0efc9f149f4b7742f081901585f22a1a0";

std::filesystem::path scratchDir()
{
    return std::filesystem::temp_directory_path() / ("kaiwa-dl-test-" + std::to_string(std::random_device{}()));
}

/// Serve exactly one HTTP response on an ephemeral port, then close.
/// Returns the port; joins via the returned thread.
struct OneShotServer
{
    SOCKET listener = INVALID_SOCKET;
    int port = 0;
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
    int lastPercent = -2;
    const std::string error =
        Update::downloadFile(server.url(), dest.string(), kPayloadSha, [&](int p) { lastPercent = p; });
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
    std::filesystem::remove_all(dir);
}
