#include <cstdio>
#include "logger/log.hpp"
#include "settings/manager.hpp"
#include "metrics/profiler.hpp"

#if defined(__GNUC__) && (__GNUC__ >= 4)
#if not defined(_WIN32) and not defined(__MINGW32__) and not defined(__MINGW64__)
__attribute__((constructor)) void init(void)
{
  puts("kaiwa_core.so: Initializing the library.");
  int traceType = Settings::SettingsManager::get().getLoggingTypeSettings();
  switch (traceType)
  {
  case 0:
    Log::get().configure(TraceType::console);
    break;
  case 1:
    Log::get().configure(TraceType::file);
    break;
  }
  int log = Settings::SettingsManager::get().getLoggingLevelSettings();
  switch (log)
  {
  case 0:
    Log::get().set_level(TraceSeverity::info);
    break;
  case 1:
    Log::get().set_level(TraceSeverity::warning);
    break;
  case 2:
    Log::get().set_level(TraceSeverity::debug);
    break;
  default:
    Log::get().set_level(TraceSeverity::info);
    break;      
  }
}

__attribute__((destructor)) void fini(void)
{
  puts("waka.so: Closing down the library.");
  Profiler::getInstance().dumpTextReport("metrics.txt");
}
#endif
#endif