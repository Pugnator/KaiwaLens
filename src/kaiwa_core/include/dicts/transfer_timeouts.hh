/**
 * @file transfer_timeouts.hh
 * @brief How long a network transfer may take: one rule for every download.
 *
 * Slow and unsteady connections are normal for the people this is for: a
 * phone's hotspot, a shared dormitory line, a train. The owner's report of
 * 2026-09-27 was 0.40.32 failing to fetch 0.40.39 with "Download failed:
 * Timeout was reached" - and the downloads each had their own clocks. The
 * dictionary and the models were cut off after ten minutes whatever they
 * had received, which on a 1 Mbit/s line is about 75 MB of a 291 MB corpus;
 * the installer gave a stalled line one minute; the update check gave the
 * whole request eight seconds.
 *
 * The rule now: nothing that is still moving is stopped by a clock.
 * - Download (installers, dictionaries, models, the game corpus): no
 *   overall limit; it fails only when NOTHING arrives for three minutes.
 * - Request (a manifest, a HEAD): small, so it has an overall limit, but a
 *   patient one - two minutes.
 * Both wait a minute to connect. A caller that must not hang (the app at
 * exit) cancels through its progress callback rather than trusting a short
 * timeout: an update check's worker is joined when KaiwaLens quits.
 */
#pragma once

#include <curl/curl.h>

#include <cstdint>

namespace Transfer
{

enum class Kind
{
    Request, ///< a small answer: a manifest, a HEAD
    Download ///< a file of any size
};

struct Timeouts
{
    int32_t connectSeconds;
    int32_t totalSeconds;        ///< 0: no overall limit
    int32_t stallBytesPerSecond; ///< slower than this for stallSeconds is a stall
    int32_t stallSeconds;
};

/// The rule, pure (tests/cpp/update/tst_transfer_timeouts.cc).
constexpr Timeouts timeoutsFor(Kind kind)
{
    return kind == Kind::Download ? Timeouts{60, 0, 1, 180} : Timeouts{60, 120, 1, 60};
}

/// The rule applied to @p curl.
inline void applyTimeouts(CURL *curl, Kind kind)
{
    const Timeouts t = timeoutsFor(kind);
    // curl reads these options as long: given as one, whatever ours are.
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, static_cast<long>(t.connectSeconds));
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(t.totalSeconds));
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, static_cast<long>(t.stallBytesPerSecond));
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, static_cast<long>(t.stallSeconds));
}

} // namespace Transfer
