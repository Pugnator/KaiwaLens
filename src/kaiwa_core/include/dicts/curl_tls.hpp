/**
 * @file curl_tls.hpp
 * @brief Give libcurl something to verify certificates against (#374).
 *
 * This curl is vendored and built against OpenSSL with no compiled-in CA
 * bundle (CURL_CA_FALLBACK=OFF, CURL_CA_EMBED empty). On Windows OpenSSL
 * has no default trust store either, so unless something sets it, EVERY
 * https request fails with "SSL peer certificate or SSH remote key was
 * not OK" — dictionaries, corpus, update check, all of it.
 *
 * It worked on development machines for one reason: the old lookup only
 * searched MSYS2 paths (C:/msys64/ucrt64/etc/ssl/certs/ca-bundle.crt),
 * which exist on a box with the toolchain installed and on no user's
 * machine anywhere. So the downloader was verified exclusively in the one
 * environment where it could not fail.
 *
 * The fix is the Windows certificate store, which is always present,
 * always current, and needs nothing shipped. The file paths remain as
 * fallbacks for systems where the native store is unavailable.
 */

#pragma once

#include <curl/curl.h>

#include <cstdlib>
#include <filesystem>
#include <string>

namespace DictManagement
{

/**
 * @brief Configure certificate trust on @p handle.
 *
 * Order:
 *   1. The OS certificate store (Windows/macOS). The only source that is
 *      guaranteed present on a user's machine.
 *   2. CURL_CA_BUNDLE, for anyone who needs to point at their own.
 *   3. A ca-bundle.crt shipped beside the executable.
 *   4. MSYS2 locations, i.e. development machines.
 *
 * @param exeDir Directory of the running executable, for step 3. May be
 *        empty when the caller does not know it.
 */
inline void applyTlsTrust(CURL *handle, const std::string &exeDir = {})
{
    if (handle == nullptr)
    {
        return;
    }

    // Always verify. The failure mode this file exists to fix is tempting
    // to "solve" by turning verification off; that would trade a broken
    // download for a silent downgrade of every download.
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);

#if defined(CURLSSLOPT_NATIVE_CA)
    // Uses the Windows (or macOS) certificate store. Harmless where the
    // TLS backend does not support it — curl reports an unknown option
    // and carries on with whatever the fallbacks below provide.
    curl_easy_setopt(handle, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_NATIVE_CA));
#endif

    // A deliberate escape hatch for testing the user's situation on a
    // development machine, where the MSYS2 bundle would otherwise mask it.
    const char *skipFiles = std::getenv("KAIWA_TLS_NATIVE_ONLY");
    if (skipFiles != nullptr && skipFiles[0] == '1')
    {
        return;
    }

    if (const char *env = std::getenv("CURL_CA_BUNDLE"); env != nullptr && env[0] != '\0')
    {
        curl_easy_setopt(handle, CURLOPT_CAINFO, env);
        return;
    }

    std::error_code ec;
    if (!exeDir.empty())
    {
        const auto shipped = std::filesystem::path(exeDir) / "ca-bundle.crt";
        if (std::filesystem::exists(shipped, ec))
        {
            curl_easy_setopt(handle, CURLOPT_CAINFO, shipped.string().c_str());
            return;
        }
    }

    for (const char *path : {"C:/msys64/ucrt64/etc/ssl/certs/ca-bundle.crt",
                             "C:/msys64/mingw64/etc/ssl/certs/ca-bundle.crt",
                             "C:/msys64/usr/ssl/certs/ca-bundle.crt",
                             "/etc/ssl/certs/ca-certificates.crt"})
    {
        if (std::filesystem::exists(path, ec))
        {
            curl_easy_setopt(handle, CURLOPT_CAINFO, path);
            return;
        }
    }
}

} // namespace DictManagement
