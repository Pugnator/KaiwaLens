cmake_minimum_required(VERSION 3.21)

project(WakaProject)

include(ExternalProject)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib)

set(CMAKE_MAKE_PROGRAM make)
SET(CMAKE_USE_RELATIVE_PATHS ON)

set(SQLPP externals/SQLiteCpp)
set(CURL externals/curl)
set(LIBXML2 externals/libxml2)
set(TinyLogger externals/logger)
set(YamlCpp externals/yaml-cpp)
set(BasicSettingsFile ${CMAKE_CURRENT_SOURCE_DIR}/wakadll/cpp/settings/basic_settings.yml)

set(WAKA_WITH_WAKALIB ON CACHE BOOL "Build the project itself")
set(WAKA_WITH_TESTS OFF CACHE BOOL "Build tests for waka.dll")
set(WAKA_WITH_QT_GUI OFF CACHE BOOL "QT graphical interface for waka.dll")
set(WAKA_WITH_CMDTOOL OFF CACHE BOOL "Commandline interface for waka.dll")
set(WAKA_WITH_INSTALLER OFF CACHE BOOL "Build the Windows installer for the project")
set(WAKA_WITH_TELEGRAM_BOT OFF CACHE BOOL "Build the telegram bot interface for waka.dll")

if(WIN32)
  add_definitions("-D_WIN32_WINNT=_WIN32_WINNT_VISTA")
  add_definitions("-D_CRT_SECURE_NO_WARNINGS")
  add_definitions("-D_CRT_NONSTDC_NO_DEPRECATE")
endif()

set(LUA_URL "https://www.lua.org/ftp/lua-5.4.6.tar.gz")

if(WIN32)
  set(LUA_BUILD_CMD cd ${CMAKE_BINARY_DIR}/externals/lua/src && make mingw)
elseif(UNIX)
  set(LUA_BUILD_CMD cd ${CMAKE_BINARY_DIR}/externals/lua/src && make linux MYCFLAGS=-fPIC)
endif()

SET(LUA_INCLUDE_DIR ${CMAKE_BINARY_DIR}/externals/lua/src)
SET(LUA_LIB_DIR ${CMAKE_BINARY_DIR}/externals/lua/src)

ExternalProject_Add(LuaCompiler
    URL ${LUA_URL}
    SOURCE_DIR ${CMAKE_BINARY_DIR}/externals/lua
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ${LUA_BUILD_CMD}
    BUILD_BYPRODUCTS ${LUA_LIB_DIR}/liblua.a
    BUILD_ALWAYS false
    BUILD_IN_SOURCE true
    DOWNLOAD_EXTRACT_TIMESTAMP true
	INSTALL_COMMAND cmake -E echo "Skipping install step."
	EXCLUDE_FROM_ALL TRUE
)

add_library(liblua STATIC IMPORTED)
set_target_properties(liblua PROPERTIES IMPORTED_LOCATION ${LUA_LIB_DIR}/liblua.a)
add_dependencies(liblua LuaCompiler)
ExternalProject_Get_property(LuaCompiler SOURCE_DIR)
message("Lua will be found at \'${SOURCE_DIR}/src\'")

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

set(ASIO_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/externals/asio-1.28.0/include)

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

set(YAML_BUILD_SHARED_LIBS OFF)
set(YAML_CPP_BUILD_TESTS=OFF)
set(YAML_CPP_BUILD_TOOLS=OFF)
set(YAML_CPP_BUILD_CONTRIB=OFF)
add_subdirectory(${YamlCpp})

set(BUILD_CURL_EXE OFF)
set(BUILD_TESTING OFF)
add_definitions(-DCURL_STATICLIB)
if(WIN32)
  set(CURL_USE_SCHANNEL ON)
elseif(UNIX)
  set(CMAKE_USE_OPENSSL ON)
endif()

add_subdirectory(${CURL})

#Build Lua modules
add_subdirectory(wakadll/lua)

#Build dictionaries
add_subdirectory(dicts)

set(ENABLE_STATIC_LIB ON)
set(ENABLE_LIB_ONLY ON)
add_subdirectory(externals/bzip2)
#Build logger
add_subdirectory(${TinyLogger})

if(UNIX)
  add_subdirectory(wakaquiz/Crow)
  add_subdirectory(wakaquiz)
endif()

#Build dictionaries
add_subdirectory(externals/libarchive)

if(UNIX)
  if (WAKA_WITH_TELEGRAM_BOT)
    add_definitions(-DHAVE_CURL)
    add_subdirectory(wakabot)
    target_include_directories(wakaBOT PUBLIC ${TinyLogger} wakadll/include)    
    target_link_libraries(wakaBOT PUBLIC TgBot ${OPENSSL_LIBRARIES} ${Boost_LIBRARIES} ${CURL_LIBRARIES} tinyLog SQLiteCpp wakaDLL)
  endif()
endif()

#Build waka library
if (WAKA_WITH_WAKALIB)
  add_subdirectory(wakadll)
endif()

#Build QT GUI
if (WAKA_WITH_QT_GUI)
  add_subdirectory(gui)
  target_include_directories(WakaGUI PUBLIC wakadll/cpp wakadll/include wakadll/include/dicts)
  target_include_directories(WakaGUI PUBLIC gui/main gui/threads gui/wordcard gui/kanjicard gui/helpers)
  add_dependencies(WakaGUI wakaDLL)
endif()

if(WAKA_WITH_TESTS)
  add_subdirectory(tests)  
  target_include_directories(wakaTest PUBLIC externals wakadll/cpp wakadll/include wakadll/include/dicts ${LUA_INCLUDE_DIR} ${TinyLogger})
endif()

if(WAKA_WITH_INSTALLER)  
  set(INNO_SETUP_SCRIPT_PATH "installer/waka.iss")
  add_custom_target(BuildInstaller 
                    COMMAND ISCC.exe ${INNO_SETUP_SCRIPT_PATH}
                    COMMENT "Building the installer using Inno Setup..."
  )
  add_dependencies(BuildInstaller wakaDLL)
endif()

add_custom_target(BasicSettings ALL DEPENDS ${BasicSettingsFile})
get_filename_component(BasicSettingsFileName ${BasicSettingsFile} NAME_WE)
add_custom_command(TARGET BasicSettings        
        COMMENT "Copying settings file ${BasicSettingsFile}"
        COMMAND ${CMAKE_COMMAND} -E copy ${BasicSettingsFile} "${CMAKE_BINARY_DIR}/${BasicSettingsFileName}.yml"
)

#Build command-line tool
if(WAKA_WITH_CMDTOOL)  
  add_subdirectory(wakacmd)
  target_include_directories(wakaCMD PUBLIC wakadll/src wakadll/include wakadll/include/dicts ${LUA_INCLUDE_DIR} ${TinyLogger} ${YamlCpp}/include)
  add_dependencies(wakaCMD wakaDLL)
endif()

if (WAKA_WITH_WAKALIB)  
  target_include_directories(wakaDLL PUBLIC ${CMAKE_BINARY_DIR}/lua)
  target_include_directories(wakaDLL PUBLIC externals)
  target_include_directories(wakaDLL PUBLIC ${CURL}/include ${MINIZ} ${LIBXML2}/include)
  target_include_directories(wakaDLL PUBLIC ${LUA_INCLUDE_DIR} ${SQLPP}/include)
  target_include_directories(wakaDLL PUBLIC ${TinyLogger})
  target_include_directories(wakaDLL PUBLIC externals/libarchive/libarchive externals/bzip2)
  target_include_directories(wakaDLL PUBLIC ${YamlCpp}/include)
  target_include_directories(wakaDLL PUBLIC ${CMAKE_BINARY_DIR}/${LIBXML2})
endif()

if (WAKA_WITH_TELEGRAM_BOT)
  target_include_directories(wakaDLL PUBLIC wakabot)
endif()

