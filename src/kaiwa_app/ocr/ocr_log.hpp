/// @file ocr_log.hpp
/// @brief Logging convenience macros for OCR module.
/// The project logger defines LOG_INFO/LOG_DEBUG but not LOG_ERROR/LOG_WARN.
/// We define them here using the same pattern.

#pragma once

#include "logger/log.hpp"

#ifndef LOG_ERROR
#define LOG_ERROR(...) Log::get().log(TraceSeverity::error, __VA_ARGS__)
#endif

#ifndef LOG_WARN
#define LOG_WARN(...) Log::get().log(TraceSeverity::warning, __VA_ARGS__)
#endif
