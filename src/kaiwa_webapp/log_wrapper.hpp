/**
 * @file log_wrapper.hpp
 * @brief Simple logging wrapper for miniapp
 */

#pragma once

#include "logger/log.hpp"

// Use the standard logger macros (they support format strings with {})
#define MINIAPP_LOG_INFO(...) LOG_INFO(__VA_ARGS__)
#define MINIAPP_LOG_DEBUG(...) LOG_DEBUG(__VA_ARGS__)
#define MINIAPP_LOG_WARNING(...) Log::get().log(TraceSeverity::warning, __VA_ARGS__)
#define MINIAPP_LOG_ERROR(...) Log::get().log(TraceSeverity::error, __VA_ARGS__)

// Also define capitalization variants for consistency
#define MINIAPP_LOG_Info(...) MINIAPP_LOG_INFO(__VA_ARGS__)
#define MINIAPP_LOG_Debug(...) MINIAPP_LOG_DEBUG(__VA_ARGS__)
#define MINIAPP_LOG_Warning(...) MINIAPP_LOG_WARNING(__VA_ARGS__)
#define MINIAPP_LOG_Error(...) MINIAPP_LOG_ERROR(__VA_ARGS__)

// Lowercase variants
#define MINIAPP_LOG_info(...) MINIAPP_LOG_INFO(__VA_ARGS__)
#define MINIAPP_LOG_debug(...) MINIAPP_LOG_DEBUG(__VA_ARGS__)
#define MINIAPP_LOG_warning(...) MINIAPP_LOG_WARNING(__VA_ARGS__)
#define MINIAPP_LOG_error(...) MINIAPP_LOG_ERROR(__VA_ARGS__)
