/**
 * @file ac_http.cc
 * @brief Minimal libcurl POST wrapper for AnkiConnect.
 */

#include "ac_http.hpp"
#include <curl/curl.h>
#include <algorithm>
#include <cctype>
#include <thread>
#include <chrono>

namespace Anki
{

    namespace
    {

        size_t writeCallback(const char *data, size_t size, size_t nmemb, void *userp)
        {
            auto *buf = static_cast<std::string *>(userp);
            size_t totalSize = size * nmemb;
            buf->append(data, totalSize);
            return totalSize;
        }

    } // anonymous namespace

    bool isLocalhostHost(const std::string &host)
    {
        if (host.empty())
            return false;
        std::string lower = host;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c)
                       { return static_cast<char>(std::tolower(c)); });
        return lower == "127.0.0.1" || lower == "::1" || lower == "localhost";
    }

    HttpResult httpPostJson(const std::string &url, const std::string &jsonBody,
                            int timeoutMs)
    {
        HttpResult result;

        CURL *curl = curl_easy_init();
        if (!curl)
        {
            result.error = "Failed to initialize libcurl";
            return result;
        }

        struct curl_slist *headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/json; charset=utf-8");
        headers = curl_slist_append(headers, "Accept: application/json");

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, jsonBody.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(jsonBody.size()));
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &result.body);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

        if (timeoutMs > 0)
        {
            curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs));
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS,
                             static_cast<long>((std::min)(timeoutMs, 3000)));
        }

        if (CURLcode res = curl_easy_perform(curl);
            res == CURLE_OK)
        {
            long httpCode = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
            result.statusCode = static_cast<int>(httpCode);
        }
        else if (res == CURLE_OPERATION_TIMEDOUT)
        {
            result.error = "Request timed out";
        }
        else if (res == CURLE_COULDNT_CONNECT)
        {
            result.error = "Could not connect to AnkiConnect";
        }
        else
        {
            result.error = std::string("HTTP error: ") + curl_easy_strerror(res);
        }

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        return result;
    }

    namespace
    {

        bool isTransientError(const HttpResult &res)
        {
            // Transient: timeout, connection refused, DNS error
            if (!res.error.empty())
            {
                if (res.error.contains("timed out"))
                    return true;
                if (res.error.contains("Could not connect"))
                    return true;
                if (res.error.contains("HTTP error"))
                    return true;
            }
            // Server errors (500+) are potentially transient
            if (res.statusCode >= 500)
                return true;
            return false;
        }

    } // anonymous namespace

    HttpResult httpPostJsonWithRetry(const std::string &url,
                                     const std::string &jsonBody,
                                     int timeoutMs,
                                     int maxRetries,
                                     const int *backoffMs)
    {
        HttpResult result = httpPostJson(url, jsonBody, timeoutMs);

        int attempt = 0;
        while (attempt < maxRetries && !result.ok() && isTransientError(result))
        {
            if (backoffMs && backoffMs[attempt] > 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs[attempt]));
            }
            result = httpPostJson(url, jsonBody, timeoutMs);
            ++attempt;
        }

        return result;
    }

} // namespace Anki
