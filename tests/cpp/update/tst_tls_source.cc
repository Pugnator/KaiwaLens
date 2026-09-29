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
