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
 *    machines that build the thing. `curl_tls.hpp` now asks the Windows
 *    certificate store first, and `KAIWA_TLS_NATIVE_ONLY=1` turns off every
 *    file fallback so that request is tested rather than masked.
 *
 * The second test below sets that variable itself: passing while quietly
 * leaning on a bundle no user has is the exact bug being guarded.
 */
#include "dicts/curl_tls.hpp"

#include <curl/curl.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

namespace
{
/// Hosts we actually depend on. The first is the one that broke.
constexpr const char *kUniDicHost = "https://clrd.ninjal.ac.jp/unidic_archive/cwj/3.1.0/unidic-cwj-3.1.0.zip";
constexpr const char *kKanjiVgHost = "https://github.com/KanjiVG/kanjivg/releases/";

std::size_t discard(void *, std::size_t size, std::size_t nmemb, void *)
{
    return size * nmemb;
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
    DictManagement::applyTlsTrust(handle);
    const CURLcode code = curl_easy_perform(handle);
    curl_easy_cleanup(handle);
    return code;
}

bool networkTestsEnabled()
{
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
    // Every file fallback off: only the OS certificate store may answer. On a
    // user's machine that is the only source there is, so if this fails the
    // shipped application fails and the development machine would never say so.
#ifdef _WIN32
    _putenv_s("KAIWA_TLS_NATIVE_ONLY", "1");
#else
    setenv("KAIWA_TLS_NATIVE_ONLY", "1", 1);
#endif

    char errbuf[CURL_ERROR_SIZE] = {0};
    const CURLcode code = reach(kKanjiVgHost, errbuf);

#ifdef _WIN32
    _putenv_s("KAIWA_TLS_NATIVE_ONLY", "");
#else
    unsetenv("KAIWA_TLS_NATIVE_ONLY");
#endif

    EXPECT_EQ(code, CURLE_OK) << "certificate verification worked only because a ca-bundle.crt happened to be on this "
                                 "machine; a user has none: "
                              << (errbuf[0] ? errbuf : curl_easy_strerror(code));
}
