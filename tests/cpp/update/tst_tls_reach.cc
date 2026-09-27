/**
 * @file tst_tls_reach.cc
 * @brief Can we actually reach the hosts we download dictionaries from? (#383)
 *
 * This is a NETWORK test and it is opt-in: set `KAIWA_TLS_NETWORK_TEST=1` to
 * run it. It exists because the failure it guards cannot be caught any other
 * way — a TLS handshake is a property of the build, the operating system and
 * the remote server together, and no unit test with a stub can observe it.
 *
 * Two defects in its history, and it is built to catch both:
 *
 * 1. **TLS 1.3.** NINJAL, which hosts UniDic, serves TLS 1.3 only and refuses
 *    TLS 1.2. Schannel on Windows 10 has no TLS 1.3, so the download failed
 *    five times per attempt and could never have succeeded. That is why the
 *    build moved to OpenSSL.
 *
 * 2. **Trust that only exists on a developer's machine.** OpenSSL has no
 *    default trust store on Windows, so certificate verification once worked
 *    only where a `ca-bundle.crt` happened to exist — MSYS2's, on the two
 *    machines that build the thing.
 *
 *    The first attempt to fix that asked curl for the Windows certificate
 *    store (CURLSSLOPT_NATIVE_CA). It does not work with the OpenSSL backend:
 *    curl's importer hands OpenSSL a certificate it cannot decode and the
 *    handshake dies with "asn1 encoding routines::illegal padding" — so the
 *    option meant to remove the need for a bundle was itself breaking every
 *    request, on both hosts below, in a shipped build. The fix is a bundle
 *    staged into build/bin by CMake and installed beside the executable.
 *
 *    `KAIWA_TLS_NO_DEV_FALLBACK=1` removes the MSYS2 paths — everything that
 *    exists only where a toolchain is installed — while keeping the shipped
 *    bundle. That is the difference between "works here" and "works for a
 *    user", and the second test below sets it deliberately.
 *
 * NOTE ON SKIPPING: these are opt-in because they need the network, and for a
 * year that meant nobody ran them and the release went out unable to download
 * anything. If you are touching TLS, run them:
 *     KAIWA_TLS_NETWORK_TEST=1 build/bin/cpp_tests.exe --gtest_filter=TlsReach.*
 */
#include "dicts/curl_tls.hpp"

#include <curl/curl.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace
{
/// Hosts we actually depend on. The first is the one that broke.
constexpr const char *kUniDicHost = "https://clrd.ninjal.ac.jp/unidic_archive/cwj/3.1.0/unidic-cwj-3.1.0.zip";
constexpr const char *kKanjiVgHost = "https://github.com/KanjiVG/kanjivg/releases/";

std::size_t discard(void *, std::size_t size, std::size_t nmemb, void *)
{
    return size * nmemb;
}

/// Directory of this test binary — which is build/bin, where CMake stages the
/// same ca-bundle.crt the installers ship. Passing it is what makes the second
/// test exercise the shipped arrangement rather than a bare handle.
std::string exeDirectory()
{
#ifdef _WIN32
    char buf[MAX_PATH] = {0};
    const DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
    {
        return {};
    }
    return std::filesystem::path(buf).parent_path().string();
#else
    std::error_code ec;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::string{} : self.parent_path().string();
#endif
}

/// HEAD the URL with the application's own trust configuration.
/// @return CURLE_OK, or the failure the app would have seen.
CURLcode reach(const char *url, char *errbuf)
{
    CURL *handle = curl_easy_init();
    if (handle == nullptr)
    {
        return CURLE_FAILED_INIT;
    }
    curl_easy_setopt(handle, CURLOPT_URL, url);
    curl_easy_setopt(handle, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, 45L);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, &discard);
    curl_easy_setopt(handle, CURLOPT_ERRORBUFFER, errbuf);
    DictManagement::applyTlsTrust(handle, exeDirectory());
    const CURLcode code = curl_easy_perform(handle);
    curl_easy_cleanup(handle);
    return code;
}

bool networkTestsEnabled()
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    const char *flag = std::getenv("KAIWA_TLS_NETWORK_TEST");
    return flag != nullptr && flag[0] == '1';
}
} // namespace

TEST(TlsReach, TheTlsThirteenOnlyHostIsReachable)
{
    if (!networkTestsEnabled())
    {
        GTEST_SKIP() << "set KAIWA_TLS_NETWORK_TEST=1 to run network tests";
    }
    char errbuf[CURL_ERROR_SIZE] = {0};
    const CURLcode code = reach(kUniDicHost, errbuf);
    EXPECT_EQ(code, CURLE_OK) << "UniDic's host is TLS 1.3 only; a build whose TLS backend cannot do TLS 1.3 fails "
                                 "here and can never download it: "
                              << (errbuf[0] ? errbuf : curl_easy_strerror(code));
}

TEST(TlsReach, TrustComesFromTheSystemNotFromADeveloperMachine)
{
    if (!networkTestsEnabled())
    {
        GTEST_SKIP() << "set KAIWA_TLS_NETWORK_TEST=1 to run network tests";
    }
    // Developer fallbacks off: the MSYS2 bundles that exist only where a
    // toolchain is installed cannot answer. What remains is what a user
    // actually has — the ca-bundle.crt shipped beside the executable. If this
    // fails, the shipped application fails, and a development machine would
    // never have said so.
#ifdef _WIN32
    _putenv_s("KAIWA_TLS_NO_DEV_FALLBACK", "1");
#else
    // NOLINTNEXTLINE(concurrency-mt-unsafe) test thread; nothing else reads the environment meanwhile
    setenv("KAIWA_TLS_NO_DEV_FALLBACK", "1", 1);
#endif

    char errbuf[CURL_ERROR_SIZE] = {0};
    const CURLcode code = reach(kKanjiVgHost, errbuf);

#ifdef _WIN32
    _putenv_s("KAIWA_TLS_NO_DEV_FALLBACK", "");
#else
    // NOLINTNEXTLINE(concurrency-mt-unsafe) test thread; nothing else reads the environment meanwhile
    unsetenv("KAIWA_TLS_NO_DEV_FALLBACK");
#endif

    EXPECT_EQ(code, CURLE_OK) << "no trust source survives on a user's machine: the developer fallbacks are off, so "
                                 "this is the shipped ca-bundle.crt beside the executable, or nothing: "
                              << (errbuf[0] ? errbuf : curl_easy_strerror(code));
}
