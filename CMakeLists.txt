cmake_minimum_required(VERSION 3.21)

project(KaiwaLens)

include(ExternalProject)
include(cmake/objdump.cmake)
include(cmake/cppcheck.cmake)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib)

set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "" FORCE)

set(CMAKE_USE_RELATIVE_PATHS ON)

set(BasicSettingsFile ${CMAKE_CURRENT_SOURCE_DIR}/src/kaiwa_core/cpp/settings/basic_settings.yml)

set(KAIWA_VERSION_FILE ${CMAKE_CURRENT_SOURCE_DIR}/src/kaiwa_core/VERSION.txt)
if(NOT EXISTS ${KAIWA_VERSION_FILE})
  message(FATAL_ERROR "Kaiwa version file not found: ${KAIWA_VERSION_FILE}")
endif()

file(STRINGS "${KAIWA_VERSION_FILE}" KAIWA_VERSION_RAW LIMIT_COUNT 1)
string(STRIP "${KAIWA_VERSION_RAW}" KAIWA_VERSION_RAW)
set(KAIWA_VERSION "${KAIWA_VERSION_RAW}" CACHE STRING "KaiwaLens version" FORCE)

string(REPLACE "." ";" _kaiwa_version_parts "${KAIWA_VERSION}")
list(LENGTH _kaiwa_version_parts _kaiwa_version_part_count)
while(_kaiwa_version_part_count LESS 4)
  list(APPEND _kaiwa_version_parts 0)
  list(LENGTH _kaiwa_version_parts _kaiwa_version_part_count)
endwhile()

foreach(_kaiwa_index RANGE 0 3)
  list(GET _kaiwa_version_parts ${_kaiwa_index} _kaiwa_part)
  string(REGEX MATCH "^[0-9]+" _kaiwa_digits "${_kaiwa_part}")
  if(_kaiwa_digits STREQUAL "")
    set(_kaiwa_digits 0)
  endif()
  if(_kaiwa_index EQUAL 0)
    set(KAIWA_VERSION_MAJOR ${_kaiwa_digits})
  elseif(_kaiwa_index EQUAL 1)
    set(KAIWA_VERSION_MINOR ${_kaiwa_digits})
  elseif(_kaiwa_index EQUAL 2)
    set(KAIWA_VERSION_PATCH ${_kaiwa_digits})
  else()
    set(KAIWA_VERSION_BUILD ${_kaiwa_digits})
  endif()
endforeach()

set(KAIWA_VERSION_MAJOR ${KAIWA_VERSION_MAJOR} CACHE INTERNAL "KaiwaLens version (major)")
set(KAIWA_VERSION_MINOR ${KAIWA_VERSION_MINOR} CACHE INTERNAL "KaiwaLens version (minor)")
set(KAIWA_VERSION_PATCH ${KAIWA_VERSION_PATCH} CACHE INTERNAL "KaiwaLens version (patch)")
set(KAIWA_VERSION_BUILD ${KAIWA_VERSION_BUILD} CACHE INTERNAL "KaiwaLens version (build)")
set(KAIWA_VERSION_STRING4 "${KAIWA_VERSION_MAJOR}.${KAIWA_VERSION_MINOR}.${KAIWA_VERSION_PATCH}.${KAIWA_VERSION_BUILD}" CACHE INTERNAL "KaiwaLens 4-part version string")

if(NOT TARGET KaiwaVersion)
  add_library(KaiwaVersion INTERFACE)
  target_compile_definitions(KaiwaVersion INTERFACE
    KAIWA_VERSION="${KAIWA_VERSION}"
    KAIWA_VERSION_MAJOR=${KAIWA_VERSION_MAJOR}
    KAIWA_VERSION_MINOR=${KAIWA_VERSION_MINOR}
    KAIWA_VERSION_PATCH=${KAIWA_VERSION_PATCH}
    KAIWA_VERSION_BUILD=${KAIWA_VERSION_BUILD}
    KAIWA_VERSION_STRING4="${KAIWA_VERSION_STRING4}"
  )
endif()

set(KAIWA_LENS_WITH_KAIWALIB ON CACHE BOOL "Build the project itself")
set(KAIWA_LENS_WITH_CMDTOOL ON CACHE BOOL "Commandline interface for kaiwa_core")
if(WIN32)
  set(KAIWA_LENS_WITH_INSTALLER ON CACHE BOOL "Build the Windows installer for the project")
  set(KAIWA_LENS_WITH_APP ON CACHE BOOL "Build the application for kaiwa_core")
endif()

if(UNIX)
  set(KAIWA_LENS_WITH_BOT ON CACHE BOOL "Build the telegram bot for kaiwa_core")
  set(KAIWA_LENS_WITH_TESTS ON CACHE BOOL "Build tests for kaiwa_core.dll")
  set(KAIWA_LENS_WITH_SERVER ON CACHE BOOL "Build the server for kaiwa_core")
endif()

if(WIN32)
  add_definitions("-D_WIN32_WINNT_VISTA=0x0600")
  add_definitions("-D_WIN32_WINNT_WIN7=0x0601")
  add_definitions("-D_WIN32_WINNT_WIN8=0x0602")
  add_definitions("-D_WIN32_WINNT_WIN10=0x0A00")  
  add_definitions("-D_CRT_SECURE_NO_WARNINGS")
  add_definitions("-D_CRT_NONSTDC_NO_DEPRECATE")
endif()

set(LUA_URL "https://www.lua.org/ftp/lua-5.4.8.tar.gz")
set(LUA_SOURCE_DIR ${CMAKE_BINARY_DIR}/externals/lua/src)

if(MSVC)
  set(LUA_BUILD_CMD ${CMAKE_COMMAND} -E chdir ${LUA_SOURCE_DIR} cmd /C msvcbuild.bat)
  set(LUA_BUILD_BYPRODUCTS ${LUA_SOURCE_DIR}/lua54.lib ${LUA_SOURCE_DIR}/lua54.dll)
  set(LUA_RUNTIME_LOCATION ${LUA_SOURCE_DIR}/lua54.dll)
elseif(WIN32)
  set(LUA_BUILD_CMD ${CMAKE_COMMAND} -E chdir ${LUA_SOURCE_DIR} make mingw)
  set(LUA_BUILD_BYPRODUCTS ${LUA_SOURCE_DIR}/liblua.a)
else()
  set(LUA_BUILD_CMD ${CMAKE_COMMAND} -E chdir ${LUA_SOURCE_DIR} make linux MYCFLAGS=-fPIC)
  set(LUA_BUILD_BYPRODUCTS ${LUA_SOURCE_DIR}/liblua.a)
endif()

set(LUA_INCLUDE_DIR ${LUA_SOURCE_DIR})
set(LUA_LIB_DIR ${LUA_SOURCE_DIR})

ExternalProject_Add(LuaCompiler
    URL ${LUA_URL}
    SOURCE_DIR ${CMAKE_BINARY_DIR}/externals/lua
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ${LUA_BUILD_CMD}
  BUILD_BYPRODUCTS ${LUA_BUILD_BYPRODUCTS}
    BUILD_ALWAYS false
    BUILD_IN_SOURCE true
    DOWNLOAD_EXTRACT_TIMESTAMP true
    INSTALL_COMMAND ${CMAKE_COMMAND} -E echo "Skipping install step."
    EXCLUDE_FROM_ALL TRUE
)

if(MSVC)
  add_library(liblua SHARED IMPORTED)
  set_target_properties(liblua PROPERTIES IMPORTED_LOCATION ${LUA_RUNTIME_LOCATION} IMPORTED_IMPLIB ${LUA_LIB_DIR}/lua54.lib)
else()
  add_library(liblua STATIC IMPORTED)
  set_target_properties(liblua PROPERTIES IMPORTED_LOCATION ${LUA_LIB_DIR}/liblua.a)
endif()
add_dependencies(liblua LuaCompiler)
ExternalProject_Get_property(LuaCompiler SOURCE_DIR)
message("Lua will be found at '${SOURCE_DIR}/src'")

add_definitions(-DASIO_STANDALONE)
add_definitions(-DASIO_HAS_STD_ADDRESSOF)
add_definitions(-DASIO_HAS_STD_ARRAY)
add_definitions(-DASIO_HAS_CSTDINT)
add_definitions(-DASIO_HAS_STD_SHARED_PTR)
add_definitions(-DASIO_HAS_STD_TYPE_TRAITS)
add_definitions(-DASIO_HAS_VARIADIC_TEMPLATES)
add_definitions(-DASIO_HAS_STD_FUNCTION)
add_definitions(-DASIO_HAS_STD_CHRONO)
add_definitions(-DBOOST_ALL_NO_LIB)
add_definitions(-D_WIN32_WINNT=0x0501)
add_definitions(-D_WINSOCK_DEPRECATED_NO_WARNINGS)

set(ASIO_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/externals/asio/asio/include)

set(LIBXML2_WITH_LZMA OFF)
set(LIBXML2_WITH_ZLIB OFF)
set(LIBXML2_WITH_ICONV OFF)
set(LIBXML2_WITH_TESTS OFF)
set(LIBXML2_WITH_PYTHON OFF)
set(LIBXML2_WITH_PROGRAMS OFF)
set(LIBXML2_WITH_THREADS ON)
set(LIBXML2_WITH_THREAD_ALLOC OFF)
set(LIBXML2_WITH_TREE ON)
add_subdirectory(externals/libxml2)

set(SQLITECPP_BUILD_EXAMPLES OFF)
set(SQLITECPP_BUILD_TESTS OFF)
set(SQLITECPP_INTERNAL_SQLITE ON)
set(SQLITECPP_RUN_CPPCHECK OFF CACHE BOOL "" FORCE)
set(SQLITECPP_RUN_CPPLINT OFF CACHE BOOL "" FORCE)
add_subdirectory(externals/SQLiteCpp)

add_subdirectory(externals/rapidcsv)

find_package(OpenSSL REQUIRED)

if(NOT OPENSSL_FOUND)
    message(FATAL_ERROR "OpenSSL not found. Please install OpenSSL and set OPENSSL_ROOT_DIR.")
endif()

message(STATUS "OpenSSL Include Dir: ${OPENSSL_INCLUDE_DIR}")
message(STATUS "OpenSSL Libraries: ${OPENSSL_LIBRARIES}")
set(BUILD_CURL_EXE OFF)
set(PICKY_COMPILER OFF)
set(BUILD_TESTING OFF)
set(CURL_USE_LIBPSL OFF)
set(CURL_DISABLE_DICT ON)
set(CURL_DISABLE_FILE ON)
set(CURL_DISABLE_FTP OFF)
set(CURL_DISABLE_GOPHER ON)
set(CURL_DISABLE_IMAP ON)
set(CURL_DISABLE_LDAP ON)
set(CURL_DISABLE_LDAPS ON)
set(CURL_DISABLE_MQTT ON)
set(CURL_DISABLE_POP3 ON)
set(CURL_DISABLE_IPFS ON)
set(CURL_DISABLE_RTSP ON)
set(CURL_DISABLE_SMB ON)
set(CURL_DISABLE_SMTP ON)
set(CURL_DISABLE_TELNET ON)
set(CURL_DISABLE_TFTP ON)
set(CURL_DISABLE_WEBSOCKETS ON)
set(CURL_TARGET_WINDOWS_VERSION 0x0A00 CACHE STRING "Target Windows version for Curl")
set(CMAKE_USE_OPENSSL ON)
set(CURL_USE_OPENSSL ON CACHE BOOL "Enable OpenSSL for SSL/TLS" FORCE)
set(CURL_SSL_BACKENDS "openssl" CACHE STRING "SSL backends to enable" FORCE)
add_subdirectory(externals/curl)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "Disable yaml-cpp helper executables" FORCE)
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "Disable yaml-cpp tests" FORCE)
add_subdirectory(externals/yaml-cpp)
#add_subdirectory(kaiwa_core/lua)
add_subdirectory(dicts)
add_subdirectory(fonts)

add_subdirectory(externals/logger)


if (KAIWA_LENS_WITH_KAIWALIB)
  add_subdirectory(src/kaiwa_core)
endif()

if(KAIWA_LENS_WITH_TESTS)
  add_subdirectory(tests)
  target_include_directories(KaiwaCPP_tests PUBLIC
    src/kaiwa_core/include
    src/kaiwa_core/include/dicts
    src/kaiwa_core/cpp
    externals
    ${LUA_INCLUDE_DIR}
    externals/logger)
endif()

if(KAIWA_LENS_WITH_INSTALLER)  
  set(INNO_SETUP_SCRIPT_PATH "installer/kaiwa.iss")
  add_custom_target(BuildInstaller 
                    COMMAND ISCC.exe ${INNO_SETUP_SCRIPT_PATH}
                    COMMENT "Building the installer using Inno Setup..."
  )
  add_dependencies(BuildInstaller KAIWA_CORE)
endif()

add_custom_target(BasicSettings ALL DEPENDS ${BasicSettingsFile})
get_filename_component(BasicSettingsFileName ${BasicSettingsFile} NAME_WE)
add_custom_command(TARGET BasicSettings PRE_BUILD      
        COMMENT "Copying settings file ${BasicSettingsFile}"
        COMMAND ${CMAKE_COMMAND} -E copy ${BasicSettingsFile} "${CMAKE_BINARY_DIR}/${BasicSettingsFileName}.yml"
)

#Build command-line tool
if(KAIWA_LENS_WITH_CMDTOOL)  
  add_subdirectory(src/kaiwa_cli)
  target_include_directories(KAIWA_CLI PUBLIC
    src/kaiwa_core/include
    src/kaiwa_core/include/dicts
    src/kaiwa_core/cpp
    src/kaiwa_core/src
    ${LUA_INCLUDE_DIR}
    externals/logger
    externals/yaml-cpp/include)
  target_link_libraries(KAIWA_CLI PUBLIC KaiwaVersion)
  add_dependencies(KAIWA_CLI KAIWA_CORE)
endif()

if (KAIWA_LENS_WITH_KAIWALIB)
  target_include_directories(KAIWA_CORE PUBLIC ${CMAKE_BINARY_DIR}/lua)
  target_include_directories(KAIWA_CORE PUBLIC externals)
  target_include_directories(KAIWA_CORE PUBLIC externals/curl/include ${MINIZ} externals/libxml2/include)
  target_include_directories(KAIWA_CORE PUBLIC ${LUA_INCLUDE_DIR} externals/SQLiteCpp/include)
  target_include_directories(KAIWA_CORE PUBLIC externals/logger)
  target_include_directories(KAIWA_CORE PUBLIC externals/libarchive/libarchive externals/bzip2)
  target_include_directories(KAIWA_CORE PUBLIC externals/yaml-cpp/include)
  target_include_directories(KAIWA_CORE PUBLIC externals/rapidcsv/src)
  target_include_directories(KAIWA_CORE PUBLIC ${CMAKE_BINARY_DIR}/externals/libxml2)
endif()

if (KAIWA_LENS_WITH_SERVER)
  add_subdirectory(src/kaiwa_server)  
  target_include_directories(KAIWA_SERVER PUBLIC kaiwa_server/Crow/include kaiwa_server/jwt/include)
  target_include_directories(KAIWA_SERVER PUBLIC
    src/kaiwa_core/include
    src/kaiwa_core/include/dicts
    src/kaiwa_core/cpp
    src/kaiwa_core/src
    ${LUA_INCLUDE_DIR}
    externals/logger
    externals/yaml-cpp/include)
  add_dependencies(KAIWA_SERVER KAIWA_CORE)
endif()

if (KAIWA_LENS_WITH_APP)
  if (WIN32)
    add_subdirectory(src/kaiwa_app)
    target_include_directories(KAIWA_APP PUBLIC
      src/kaiwa_core/include
      src/kaiwa_core/include/dicts
      src/kaiwa_core/cpp
      src/kaiwa_core/src
      ${LUA_INCLUDE_DIR}
      externals/logger
      externals/yaml-cpp/include)
    target_link_libraries(KAIWA_APP PUBLIC KaiwaVersion KAIWA_CORE tinyLog)
    add_dependencies(KAIWA_APP KAIWA_CORE)
  endif()
endif()

if (KAIWA_LENS_WITH_BOT)
  if (NOT WIN32)
    add_subdirectory(src/kaiwa_bot)
    target_include_directories(KAIWA_BOT PUBLIC
      src/kaiwa_core/include
      src/kaiwa_core/include/dicts
      src/kaiwa_core/cpp
      src/kaiwa_core/src
      ${LUA_INCLUDE_DIR}
      externals/logger
      externals/yaml-cpp/include)
    target_link_libraries(KAIWA_BOT PUBLIC KAIWA_CORE tinyLog)
    add_dependencies(KAIWA_BOT KAIWA_CORE)
  else()
    message(AUTHOR_WARNING "Window platform is not supported yet, skipping.")
  endif()
endif()

install(TARGETS KAIWA_CORE DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})