/// @file speechd.hh
/// @brief speech-dispatcher's client library as a table of functions
/// (spec 026 T083, research R10), so a test can stand in for it.
///
/// The library is opened at run time (libspeechd.so.2), as PipeWire is: a
/// machine without speech-dispatcher still runs KaiwaLens, and the card
/// says why it cannot speak. Only the calls KaiwaLens makes are here, with
/// the library's own C signatures; the connection is an opaque pointer.
#pragma once
#include <cstdint>

namespace Kaiwa::Platform::Speechd
{

struct SpdConnection; ///< SPDConnection, never looked inside

/// SPDVoice: the library's own layout (libspeechd_types.h).
struct SpdVoice
{
    char *name;
    char *language;
    char *variant;
};

struct Api
{
    // NOLINTBEGIN(readability-identifier-naming) the library's names
    SpdConnection *(*spd_open2)(const char *clientName, const char *connectionName, const char *userName, int32_t mode,
                                void *address, int32_t autospawn, char **errorResult) = nullptr;
    void (*spd_close)(SpdConnection *connection) = nullptr;
    char **(*spd_list_modules)(SpdConnection *connection) = nullptr;
    void (*free_spd_modules)(char **modules) = nullptr;
    int32_t (*spd_set_output_module)(SpdConnection *connection, const char *module) = nullptr;
    SpdVoice **(*spd_list_synthesis_voices)(SpdConnection *connection) = nullptr;
    void (*free_spd_voices)(SpdVoice **voices) = nullptr;
    int32_t (*spd_set_synthesis_voice)(SpdConnection *connection, const char *voice) = nullptr;
    int32_t (*spd_set_language)(SpdConnection *connection, const char *language) = nullptr;
    int32_t (*spd_say)(SpdConnection *connection, int32_t priority, const char *text) = nullptr;
    int32_t (*spd_cancel)(SpdConnection *connection) = nullptr;
    // NOLINTEND(readability-identifier-naming)
};

/// SPD_MODE_SINGLE and SPD_TEXT, from the library's enums.
inline constexpr int32_t kModeSingle = 0;
inline constexpr int32_t kPriorityText = 3;

/// Use @p api instead of the library, and forget any connection; nullptr
/// goes back to the library. Tests only.
void setLibraryForTests(const Api *api);

} // namespace Kaiwa::Platform::Speechd
