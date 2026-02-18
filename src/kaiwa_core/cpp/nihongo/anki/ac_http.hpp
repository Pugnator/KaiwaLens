/**
 * @file ac_http.hpp
 * @brief Minimal libcurl HTTP POST wrapper for AnkiConnect.
 */

#ifndef AC_HTTP_HPP
#define AC_HTTP_HPP

#include <string>

namespace Anki
{

    /**
     * Result of an HTTP POST request.
     */
    struct HttpResult
    {
        int statusCode = 0; ///< HTTP status code (0 on connection error)
        std::string body;   ///< Response body
        std::string error;  ///< Error message (empty on success)
        bool ok() const { return statusCode >= 200 && statusCode < 300 && error.empty(); }
    };

    /**
     * Perform an HTTP POST with JSON body to the given URL.
     *
     * Uses libcurl with CURLOPT_POST. Content-Type is set to application/json.
     *
     * @param url       Full URL (e.g. "http://127.0.0.1:8765").
     * @param jsonBody  JSON request body.
     * @param timeoutMs Timeout in milliseconds (0 = no timeout).
     * @return          HttpResult with status, body, and error.
     */
    HttpResult httpPostJson(const std::string &url, const std::string &jsonBody,
                            int timeoutMs = 5000);

    /**
     * Validate that a host is in the localhost allowlist.
     *
     * @param host  Hostname or IP to validate.
     * @return      true if the host is localhost (127.0.0.1, ::1, localhost).
     */
    bool isLocalhostHost(const std::string &host);

    /**
     * HTTP POST with retry/backoff for transient errors.
     *
     * Retries only on timeout and connection-refused errors.
     * Never retries on duplicate, validation, or AnkiConnect errors.
     *
     * @param url        Full URL.
     * @param jsonBody   JSON request body.
     * @param timeoutMs  Timeout per attempt.
     * @param maxRetries Max number of retries (0 = no retry).
     * @param backoffMs  Array of backoff durations in ms (e.g. {1000, 3000}).
     *                   Size must be >= maxRetries.
     * @return           HttpResult from last attempt.
     */
    HttpResult httpPostJsonWithRetry(const std::string &url,
                                     const std::string &jsonBody,
                                     int timeoutMs,
                                     int maxRetries,
                                     const int *backoffMs);

} // namespace Anki

#endif // AC_HTTP_HPP
