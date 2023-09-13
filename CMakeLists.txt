cmake_minimum_required(VERSION 3.21)

project(WakaProject)

include(ExternalProject)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib)

set(SQLPP externals/SQLiteCpp)
set(ZLIB externals/zlib-ng)
set(CURL externals/curl)
set(LIBXML2 externals/libxml2)
set(TinyLogger externals/logger)
set(YamlCpp externals/yaml-cpp)
set(BasicSettingsFile ${CMAKE_CURRENT_SOURCE_DIR}/wakadll/src/settings/basic_settings.yml)

set(WITH_WAKALIB ON CACHE BOOL "Build the project itself")
set(WAKA_WITH_TESTS OFF CACHE BOOL "Build tests for waka.dll")
set(WITH_QT_GUI ON CACHE BOOL "QT graphical interface for waka.dll")
set(WITH_CMDTOOL OFF CACHE BOOL "Commandline interface for waka.dll")

set(LUA_URL "https://www.lua.org/ftp/lua-5.4.6.tar.gz")

if(WIN32)
  set(LUA_BUILD_CMD cd ${CMAKE_BINARY_DIR}/externals/lua/src && make mingw)
elseif(UNIX)
  set(LUA_BUILD_CMD cd ${CMAKE_BINARY_DIR}/externals/lua/src && make linux MYCFLAGS=-fPIC)
endif()

ExternalProject_Add(LuaCompiler
    URL ${LUA_URL}
    SOURCE_DIR ${CMAKE_BINARY_DIR}/externals/lua
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ${LUA_BUILD_CMD}
    BUILD_ALWAYS false
    BUILD_IN_SOURCE true
    DOWNLOAD_EXTRACT_TIMESTAMP true
	INSTALL_COMMAND cmake -E echo "Skipping install step."
	EXCLUDE_FROM_ALL TRUE
)

SET(LUA_INCLUDE_DIR ${CMAKE_BINARY_DIR}/externals/lua/src)
SET(LUA_LIB_DIR ${CMAKE_BINARY_DIR}/externals/lua/src)

add_library(liblua STATIC IMPORTED)
set_target_properties(liblua PROPERTIES IMPORTED_LOCATION ${LUA_LIB_DIR}/liblua.a)
ExternalProject_Get_property(LuaCompiler SOURCE_DIR)
message("Lua will be found at \'${SOURCE_DIR}/src\'")

#Build LibXml2
set(LIBXML2_WITH_LZMA OFF)
set(LIBXML2_WITH_ZLIB OFF)
set(LIBXML2_WITH_ICONV OFF)
set(LIBXML2_WITH_TESTS OFF)
set(LIBXML2_WITH_PYTHON OFF)
set(LIBXML2_WITH_PROGRAMS OFF)
set(LIBXML2_WITH_THREADS ON)
set(LIBXML2_WITH_THREAD_ALLOC OFF)
set(LIBXML2_WITH_TREE ON)
add_subdirectory(${LIBXML2})
add_subdirectory(${SQLPP})
set(ZLIB_ENABLE_TESTS OFF)
set(ZLIBNG_ENABLE_TESTS OFF)
set(ZLIB_COMPAT ON)
set(WITH_GTEST OFF)
add_subdirectory(${ZLIB})

set(YAML_BUILD_SHARED_LIBS OFF)
set(YAML_CPP_BUILD_TESTS=OFF)
add_subdirectory(${YamlCpp})

set(OPTIM "-Ofast")
#Build Curl
set(BUILD_CURL_EXE OFF)
set(BUILD_TESTING OFF)

if(WIN32)
  set(CURL_USE_SCHANNEL ON)
elseif(UNIX)
  set(CMAKE_USE_OPENSSL ON)
endif()

add_subdirectory(${CURL})

#Build Lua modules
add_subdirectory(lua)

#Build dictionaries
add_subdirectory(dicts)

#Build logger
add_subdirectory(${TinyLogger})

#Build waka library
if (WITH_WAKALIB)
  add_subdirectory(wakadll)
endif()

#Build QT GUI
if (WITH_QT_GUI)
  add_subdirectory(gui)
  target_include_directories(wakaGUI PUBLIC wakadll/src wakadll/include wakadll/include/dicts)
  target_include_directories(wakaGUI PUBLIC gui/main gui/threads gui/wordcard gui/kanjicard gui/helpers)
  add_dependencies(wakaGUI wakaDLL)
endif()

if(WAKA_WITH_TESTS)
  add_subdirectory(tests)  
  target_include_directories(wakaTest PUBLIC externals wakadll/src wakadll/include wakadll/include/dicts ${LUA_INCLUDE_DIR} ${TinyLogger})
endif()


add_custom_target(BasicSettings ALL DEPENDS ${BasicSettingsFile})
get_filename_component(BasicSettingsFileName ${BasicSettingsFile} NAME_WE)
add_custom_command(TARGET BasicSettings        
        COMMENT "Copying settings file ${BasicSettingsFile}"
        COMMAND ${CMAKE_COMMAND} -E copy ${BasicSettingsFile} "${CMAKE_BINARY_DIR}/wakadll/${BasicSettingsFileName}.yml"
)

target_include_directories(wakaDLL PUBLIC ${CMAKE_BINARY_DIR}/lua)
target_include_directories(wakaDLL PUBLIC externals)
target_include_directories(wakaDLL PUBLIC ${CURL}/include ${MINIZ} ${ZLIB} ${GZIP} ${LIBXML2}/include)
target_include_directories(wakaDLL PUBLIC ${LUA_INCLUDE_DIR} ${ZLIB} ${SQLPP}/include)
target_include_directories(wakaDLL PUBLIC ${TinyLogger})
target_include_directories(wakaDLL PUBLIC ${YamlCpp}/include)
target_include_directories(wakaDLL PUBLIC ${CMAKE_BINARY_DIR}/${ZLIB} ${CMAKE_BINARY_DIR}/${LIBXML2})


#Build command-line tool
if(WITH_CMDTOOL)  
  add_subdirectory(wakacmd)
  target_include_directories(wakaCMD PUBLIC wakadll/src wakadll/include wakadll/include/dicts ${LUA_INCLUDE_DIR} ${TinyLogger} ${YamlCpp}/include)
  add_dependencies(wakaCMD wakaDLL)
endif()