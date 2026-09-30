/**
 * @file tst_tls_source.cc
 * @brief Every system's downloads have certificates to trust (spec 028 T008,
 * research R6).
 *
 * On macOS the trust came from curl's native-CA option, which with OpenSSL
 * reads the keychain only from curl 8.17 on; the vendored 8.15 would have
 * trusted nothing, and every dictionary download would have failed on the
 * first run. No network here: this asks only where the trust comes from,
 * as the application sets it up from build/bin, and that the file is there.
 */

#include "dicts/curl_tls.hh"
#include "util/self_path.hh"

#include <curl/curl.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <string>

// Sweep 2026-09-30, F23: a request that starts on HTTPS may be redirected
// only to HTTPS - curl's default would follow it to plain HTTP. Requests
// that start elsewhere (the tests' local http:// server, file://) are left
// as curl has them.
TEST(TlsSource, AnHttpsRequestIsRedirectedOnlyToHttps)
{
    EXPECT_EQ(DictManagement::redirectProtocolsFor("https://kaiwalens.org/downloads/kaiwa_latest.json"), "https");
    EXPECT_EQ(DictManagement::redirectProtocolsFor("HTTPS://www.edrdg.org/pub/Nihongo/JMdict.gz"), "https");
    EXPECT_EQ(DictManagement::redirectProtocolsFor("http://127.0.0.1:8080/installer.exe"), "");
    EXPECT_EQ(DictManagement::redirectProtocolsFor("file:///tmp/models/manifest.json"), "");
    EXPECT_EQ(DictManagement::redirectProtocolsFor("https"), "") << "no scheme separator: not a URL";
    EXPECT_EQ(DictManagement::redirectProtocolsFor(""), "");

    // And the option takes: curl accepts the list on a real handle.
    CURL *handle = curl_easy_init();
    ASSERT_NE(handle, nullptr);
    EXPECT_EQ(curl_easy_setopt(handle, CURLOPT_REDIR_PROTOCOLS_STR, "https"), CURLE_OK);
    DictManagement::keepRedirectsOnHttps(handle, "https://kaiwalens.org/");
    curl_easy_cleanup(handle);
}

TEST(TlsSource, TheTrustSetupNamesACertificateSourceThatExists)
{
    CURL *handle = curl_easy_init();
    ASSERT_NE(handle, nullptr);
    const std::string source = DictManagement::applyTlsTrust(handle, Util::selfPath().parent_path().string());
    curl_easy_cleanup(handle);

    ASSERT_EQ(source.rfind("none", 0), std::string::npos) << source;
    ASSERT_NE(source, "no-handle");
    if (source == "os-store")
    {
        return; // Android's own store: nothing on disk to look at
    }
    // "CURL_CA_BUNDLE=<file>", "system <file>", "dev fallback <file>" or the
    // file itself: whichever it is, the file must exist.
    std::string file = source;
    for (const char *prefix : {"CURL_CA_BUNDLE=", "system ", "dev fallback "})
    {
        if (file.rfind(prefix, 0) == 0)
        {
            file = file.substr(std::string(prefix).size());
        }
    }
    EXPECT_TRUE(std::filesystem::exists(file)) << source;
}

#if defined(__APPLE__) || defined(_WIN32)
TEST(TlsSource, WindowsAndMacOSUseTheBundleShippedBesideTheBinary)
{
    // Neither system gives OpenSSL a trust store; build/bin holds the one
    // the packages ship (CMakeLists.txt, "CA bundle").
    const auto shipped = Util::selfPath().parent_path() / "ca-bundle.crt";
    ASSERT_TRUE(std::filesystem::exists(shipped)) << shipped;
    CURL *handle = curl_easy_init();
    ASSERT_NE(handle, nullptr);
    const std::string source = DictManagement::applyTlsTrust(handle, shipped.parent_path().string());
    curl_easy_cleanup(handle);
    // CURL_CA_BUNDLE, when a developer set it, comes first by design.
    if (source.rfind("CURL_CA_BUNDLE=", 0) != 0)
    {
        EXPECT_EQ(source, shipped.string());
    }
}
#endif
