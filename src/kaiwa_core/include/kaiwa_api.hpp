/**
 * @file kaiwa_api.hpp
 * @brief Export/import marking for the kaiwa_core DLL boundary (issue #300).
 *
 * The rule: headers under include/ describe the public ABI, and everything
 * meant to be callable from outside the DLL is marked KAIWA_API — at class
 * level for exported types, per declaration for free functions and data.
 * Everything under cpp/ is internal and must not use KAIWA_API.
 *
 * KAIWA_CORE_BUILD is defined by the KAIWA_CORE target only, so the same
 * headers read as dllexport while building the DLL and as dllimport in every
 * consumer (kaiwa_app, kaiwa_cli, the tests). The import branch existed only
 * implicitly before — consumers compiled these headers as if they were
 * exporting, and MinGW's auto-import quietly papered over it. On MSVC that
 * is a genuine defect, and the if(MSVC) branches elsewhere say we intend to
 * build there eventually.
 *
 * CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS is still ON as a transition net; retiring
 * it (and the duplicate-compilation workaround in the test build that exists
 * because export-all misses C++ class symbols) is the remainder of #300.
 */
#pragma once

#if defined(_WIN32)
#if defined(KAIWA_CORE_BUILD)
#define KAIWA_API __declspec(dllexport)
#else
#define KAIWA_API __declspec(dllimport)
#endif
#else
#define KAIWA_API __attribute__((visibility("default")))
#endif
