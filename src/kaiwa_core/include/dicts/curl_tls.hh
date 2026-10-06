/**
 * @file curl_tls.hh
 * @brief Give libcurl something to verify certificates against (#374).
 *
 * HISTORY, because it explains the shape of this file. curl used to be
 * built here against OpenSSL with no compiled-in CA bundle
 * (CURL_CA_FALLBACK=OFF, CURL_CA_EMBED empty), and OpenSSL has no default
 * trust store on Windows - so unless something set one, EVERY https
 * request failed with "SSL peer certificate or SSH remote key was not
 * OK": dictionaries, corpus, update check, all of it. It worked on
 * development machines for one reason only: the lookup searched MSYS2
 * paths, which exist on a box with the toolchain installed and on no
 * user's machine anywhere. The downloader was verified exclusively in the
 * one environment where it could not fail.
 *
 * That was then fixed by moving Windows to SCHANNEL, and this file used to
 * say so. It is no longer true. #383 moved the build BACK to OpenSSL,
 * because NINJAL serves UniDic over TLS 1.3 only and Schannel on Windows 10
 * cannot speak TLS 1.3 at all. The comment here was not updated, and the
 * reasoning that depended on it quietly stopped holding: OpenSSL is once
 * again the backend, and OpenSSL once again has no trust store on Windows.
 *
 * The second attempt at solving that was CURLSSLOPT_NATIVE_CA - ask curl to
 * import the Windows certificate store. **It does not work with the OpenSSL
 * backend on Windows.** Measured against this build (libcurl 8.15.0-DEV,
 * OpenSSL 3.6.4), every https request dies in the handshake:
 *
 *     result=35 (SSL connect error)
 *     error:068000DD:asn1 encoding routines::illegal padding
 *
 * for github.com and clrd.ninjal.ac.jp alike, while the SAME build with the
 * flag off and a CA file returns 200 for both. curl's importer hands OpenSSL
 * a certificate from the store that it cannot decode, and that poisons the
 * whole verification. The visible symptom is every download failing -
 * dictionaries, corpus, models, update check - with "SSL connect error".
 *
 * So on Windows the answer is a SHIPPED bundle, and the flag is off there.
 * The bundle is staged into the output directory by CMakeLists.txt and
 * installed next to the executable, which is what step 3 below looks for.
 * NATIVE_CA is left for Android. macOS ships the bundle too (spec 028 R6):
 * with OpenSSL, curl reads the Apple keychain only from 8.17 on, and this
 * is 8.15, so the flag would have left a Mac with no trust at all.
 *
 * What remains below still earns its place: the explicit VERIFYPEER /
 * VERIFYHOST (never let a fix for a broken download become a silent
 * downgrade), CURL_CA_BUNDLE for anyone pointing at their own trust, and
 * the file fallbacks, which are now the primary path on Windows rather
 * than a developer-machine convenience.
 */

#pragma once

#include <cstdint>
#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace DictManagement
{

/**
 * @brief Which schemes a redirect of a request for @p url may lead to.
 *
 * "https" when @p url is HTTPS: a request that starts encrypted and
 * verified stays so, however many redirects it follows. curl's default
 * allows HTTP, HTTPS, FTP and FTPS, so an HTTPS origin, or anything able to
 * answer for it, could send the update manifest, the installer or a
 * dictionary to plain HTTP (sweep 2026-09-30, F23). Empty otherwise: a
 * request that already starts elsewhere (a test's local http:// server,
 * file:// for the model updater's offline tests) keeps curl's defaults.
 */
inline std::string redirectProtocolsFor(const std::string &url)
{
    std::string scheme = url.substr(0, url.find("://"));
    std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                   [](uint8_t c) { return static_cast<char>(std::tolower(c)); });
    return scheme == "https" && url.find("://") != std::string::npos ? "https" : "";
}

/// Applies redirectProtocolsFor(@p url) to @p handle. Call beside
/// CURLOPT_FOLLOWLOCATION, with the URL the request starts from.
inline void keepRedirectsOnHttps(CURL *handle, const std::string &url)
{
    if (const std::string allowed = redirectProtocolsFor(url); handle != nullptr && !allowed.empty())
    {
        curl_easy_setopt(handle, CURLOPT_REDIR_PROTOCOLS_STR, allowed.c_str());
    }
}

/**
 * @brief Configure certificate trust on @p handle.
 *
 * Order:
 *   1. The OS certificate store — Android only; see the header for why not
 *      Windows or macOS.
 *   2. CURL_CA_BUNDLE, for anyone who needs to point at their own.
 *   3. A ca-bundle.crt shipped beside the executable. On Windows this is
 *      the one that matters: it is what a user actually has.
 *   4. On desktop Linux, the system's bundle, wherever the distribution
 *      keeps it; on macOS, /etc/ssl/cert.pem.
 *   5. MSYS2 locations, i.e. development machines only.
 *
 * @param exeDir The folder of files shipped with the program
 *        (Settings::getResourcesDir(): beside the executable on Windows),
 *        for step 3. May be empty when the caller does not know it.
 * @return Which source answered, for logging. "none" means the request is
 *         about to fail and this is why - the one fact that was impossible
 *         to establish from a user's log while this bug was being chased.
 */
inline std::string applyTlsTrust(CURL *handle, const std::string &exeDir = {})
{
    if (handle == nullptr)
    {
        return "no-handle";
    }

    // Always verify. The failure mode this file exists to fix is tempting
    // to "solve" by turning verification off; that would trade a broken
    // download for a silent downgrade of every download.
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);

#if defined(CURLSSLOPT_NATIVE_CA) && !defined(_WIN32) && !defined(__APPLE__) &&                                        \
    !(defined(__linux__) && !defined(__ANDROID__))
    // The OS certificate store.
    //
    // Not on macOS (spec 028 R6): with OpenSSL, curl imports the keychain
    // only from 8.17 on, and the vendored curl is 8.15. The shipped bundle
    // at step 3 is what a Mac uses, as Windows does.
    //
    // Not on desktop Linux either (spec 026 T030): with OpenSSL the flag is
    // ignored there, and curl falls back to the bundle path found where it
    // was BUILT - /etc/ssl/certs/ca-certificates.crt for a package built on
    // Ubuntu, which Fedora does not have. Linux gets its own list below.
    //
    // NOT on Windows: see the file header. With the OpenSSL backend this
    // build uses, curl's Windows-store importer feeds OpenSSL a certificate
    // it cannot parse and the handshake fails outright - so the option that
    // was supposed to remove the need for a shipped bundle is precisely what
    // breaks every download. Turning it off is half the fix; the other half
    // is the ca-bundle.crt now installed beside the executable, found at
    // step 3 below.
    curl_easy_setopt(handle, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_NATIVE_CA));
    return "os-store";
#endif

    // NOLINTNEXTLINE(concurrency-mt-unsafe) the program never writes its environment
    if (const char *env = std::getenv("CURL_CA_BUNDLE"); env != nullptr && env[0] != '\0')
    {
        curl_easy_setopt(handle, CURLOPT_CAINFO, env);
        return std::string("CURL_CA_BUNDLE=") + env;
    }

    std::error_code ec;
    // Named explicitly when absent: "the shipped bundle is not where it should
    // be" is a different fault from "no bundle anywhere", and a user's log has
    // to be able to tell them apart. Recorded rather than returned, so a
    // developer machine still falls through to the paths below.
    std::string missing;
    if (!exeDir.empty())
    {
        const auto shipped = std::filesystem::path(exeDir) / "ca-bundle.crt";
        if (std::filesystem::exists(shipped, ec))
        {
            curl_easy_setopt(handle, CURLOPT_CAINFO, shipped.string().c_str());
            return shipped.string();
        }
        missing = " (no bundle at " + shipped.string() + ")";
    }

#if (defined(__linux__) && !defined(__ANDROID__)) || defined(__APPLE__)
    // The system's own bundle, where each family of distributions keeps it
    // (the list Go's crypto/x509 searches); macOS keeps one at
    // /etc/ssl/cert.pem. This is what a Linux user has - not a
    // developer-machine fallback - so KAIWA_TLS_NO_DEV_FALLBACK keeps it.
    for (const char *path : {"/etc/ssl/certs/ca-certificates.crt",                // Debian, Ubuntu, Arch, Gentoo
                             "/etc/pki/tls/certs/ca-bundle.crt",                  // Fedora, RHEL
                             "/etc/ssl/ca-bundle.pem",                            // openSUSE
                             "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", // CentOS, RHEL 7
                             "/etc/ssl/cert.pem"})                                // Alpine, macOS
    {
        if (std::filesystem::exists(path, ec))
        {
            curl_easy_setopt(handle, CURLOPT_CAINFO, path);
            return std::string("system ") + path;
        }
    }
#endif

    // Everything past this point exists only on a machine with a toolchain
    // on it. KAIWA_TLS_NO_DEV_FALLBACK=1 removes them, which is how a test
    // can ask "would this work for a user?" on a developer's box - the
    // question the old code got wrong for a whole release.
    // NOLINTNEXTLINE(concurrency-mt-unsafe) the program never writes its environment
    if (const char *noDev = std::getenv("KAIWA_TLS_NO_DEV_FALLBACK"); noDev != nullptr && noDev[0] == '1')
    {
        return "none, dev fallbacks disabled" + missing;
    }

    for (const char *path : {"C:/msys64/ucrt64/etc/ssl/certs/ca-bundle.crt",
                             "C:/msys64/mingw64/etc/ssl/certs/ca-bundle.crt", "C:/msys64/usr/ssl/certs/ca-bundle.crt"})
    {
        if (std::filesystem::exists(path, ec))
        {
            curl_easy_setopt(handle, CURLOPT_CAINFO, path);
            return std::string("dev fallback ") + path;
        }
    }
    return "none" + missing;
}

} // namespace DictManagement
