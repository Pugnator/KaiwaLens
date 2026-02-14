cmake_minimum_required(VERSION 3.21)

project(KAIWA_BOT LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The bot is Linux-only for now
if(UNIX)
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
      set(CODE_COVERAGE "-fprofile-arcs -ftest-coverage")
      set(LIBCODE_COVERAGE "-lgcov --coverage")
      set(OPTIM "-ggdb -Og")
      add_definitions(-DKAIWA_DEBUG)
  else()
      set(OPTIM "-Ofast")
      add_definitions(-DKAIWA_RELEASE)
  endif()

  set(CFLAGS "${CFLAGS} ${OPTIM}")
  set(CXXFLAGS "${CXXFLAGS} ${OPTIM}")

  set(CMAKE_DISABLE_FIND_PACKAGE_CURL TRUE)

  add_definitions(-DBOOST_BIND_GLOBAL_PLACEHOLDERS)
  set(TGBOT_DISABLE_NAGLES_ALGORITHM ON)
  add_subdirectory(tgbot-cpp)
  set(LLAMA_USE_SYSTEM_GGML OFF)
  add_subdirectory(llama.cpp)

  set(CPPSRC
    kaiwabot.cc
    botcommander.cc
    callback.cc
    commands.cc
    commands/command_global.cc
    commands/command_quiz.cc
    commands/command_search.cc
    commands/command_explain.cc
    eventsmanager.cc
    usermanager.cc
    llm.cc
    )

  add_executable(KAIWA_BOT ${CPPSRC})
  separate_release_and_debug(KAIWA_BOT)
  set_target_properties(KAIWA_BOT PROPERTIES OUTPUT_NAME "kaiwa_bot")

  target_include_directories(KAIWA_BOT PRIVATE tgbot-cpp/include llama.cpp/include llama.cpp/ggml/include)
  add_dependencies(KAIWA_CORE SQLiteCpp sqlite3 libcurl yaml-cpp)

  target_link_libraries(KAIWA_BOT PUBLIC KAIWA_CORE tinyLog CURL::libcurl TgBot SQLiteCpp sqlite3 llama -Wl,--build-id)
endif()  # UNIX