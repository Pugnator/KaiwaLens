#pragma once

/**
 * @brief The few places where GCC and MSVC spell the same thing differently.
 *
 * Kept deliberately small (#381). This is not a portability layer; it exists
 * so that a compiler difference is written down once instead of growing an
 * `#ifdef` at every call site. Anything that needs more than a spelling
 * change belongs in the code that needs it, with the reason attached.
 */

/**
 * @brief The enclosing function, with its signature, for a log line.
 *
 * `__PRETTY_FUNCTION__` is a GCC/Clang extension and `__FUNCSIG__` is its
 * MSVC counterpart; neither is standard. Both give the full signature, which
 * is what a "SQL exception at ..." line is for - the bare `__func__` names
 * an overload set rather than the overload that threw.
 */
#if defined(_MSC_VER) && !defined(__clang__)
#define KAIWA_PRETTY_FUNCTION __FUNCSIG__
#else
#define KAIWA_PRETTY_FUNCTION __PRETTY_FUNCTION__
#endif
