# Build Lua from its own sources, with CMake, on every toolchain.
#
# Replaces two ExternalProject branches that each depended on something
# outside CMake (#381):
#
#   MSVC  ran `msvcbuild.bat` in the extracted tree. The Lua 5.4.8 tarball
#         does not contain that file - it was dropped upstream years ago -
#         so the MSVC configure succeeded and the link then failed with no
#         lua54.lib. Dead code that looked like support.
#   MinGW ran `make mingw`, which needs an MSYS2 `make` on PATH. That works
#         on a developer box and is one more thing a fresh checkout can be
#         missing for no good reason.
#
# Lua's sources are 30-odd C files with no configuration step, so compiling
# them directly is both simpler and portable. The tarball is still fetched
# by ExternalProject (the URL and hash stay in one place); only the build of
# it moves here.
#
# Two artefacts are needed:
#   liblua     - the interpreter, linked into kaiwa_core
#   luac       - the bytecode compiler, run at build time to produce the
#                .luac files that get embedded (see resources_map.cc)

set(_LUA_SRC ${LUA_SOURCE_DIR})

# lua.c and luac.c each carry a main(); everything else is the library.
set(_LUA_LIB_SOURCES
  lapi.c lauxlib.c lbaselib.c lcode.c lcorolib.c lctype.c ldblib.c ldebug.c
  ldo.c ldump.c lfunc.c lgc.c linit.c liolib.c llex.c lmathlib.c lmem.c
  loadlib.c lobject.c lopcodes.c loslib.c lparser.c lstate.c lstring.c
  lstrlib.c ltable.c ltablib.c ltm.c lundump.c lutf8lib.c lvm.c lzio.c)

set(_LUA_LIB_PATHS "")
foreach(_f ${_LUA_LIB_SOURCES})
  list(APPEND _LUA_LIB_PATHS ${_LUA_SRC}/${_f})
endforeach()

# The sources do not exist until LuaCompiler has downloaded and extracted the
# tarball, so they have to be declared generated or CMake refuses to generate.
set_source_files_properties(${_LUA_LIB_PATHS} ${_LUA_SRC}/luac.c PROPERTIES GENERATED TRUE)

add_library(liblua STATIC ${_LUA_LIB_PATHS})
add_dependencies(liblua LuaCompiler)
target_include_directories(liblua PUBLIC ${_LUA_SRC})
set_target_properties(liblua PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(WIN32)
  # LUA_USE_WINDOWS is what lua.h picks by default on Windows; naming it is
  # documentation rather than necessity.
  target_compile_definitions(liblua PRIVATE LUA_USE_WINDOWS)
elseif(APPLE)
  target_compile_definitions(liblua PRIVATE LUA_USE_MACOSX)
else()
  target_compile_definitions(liblua PRIVATE LUA_USE_LINUX)
  target_link_libraries(liblua PUBLIC m dl)
endif()

if(MSVC)
  # Lua is C89-with-extensions and trips MSVC's CRT deprecation warnings by
  # the hundred; they are upstream's business, not ours.
  target_compile_definitions(liblua PRIVATE _CRT_SECURE_NO_WARNINGS)
  target_compile_options(liblua PRIVATE /wd4334 /wd4310)
else()
  target_compile_options(liblua PRIVATE -w)
endif()

# luac, needed at build time to compile the Lua rule tables to bytecode.
add_executable(luac ${_LUA_SRC}/luac.c)
add_dependencies(luac liblua)
target_link_libraries(luac PRIVATE liblua)
if(MSVC)
  target_compile_definitions(luac PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(luac PRIVATE -w)
endif()
set_target_properties(luac PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/luac_bin)

# What the rest of the build refers to. LUAC_EXECUTABLE replaces the previous
# assumption that a `luac` binary appeared next to the extracted sources.
set(LUAC_EXECUTABLE $<TARGET_FILE:luac> CACHE INTERNAL "Lua bytecode compiler")
