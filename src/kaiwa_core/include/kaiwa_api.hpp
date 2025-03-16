#pragma once

#ifdef _WIN32
#define KAIWA_API __declspec(dllexport)
#else
#define KAIWA_API __attribute__((visibility("default")))
#endif
