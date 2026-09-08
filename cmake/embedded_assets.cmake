# Supply the asset symbols INCBIN cannot define without inline assembly (#381).
#
# incbin.h embeds a file with a `.incbin` assembler directive inside an
# `__asm__` block. MSVC has no x64 inline assembler, and incbin.h knows it:
# under _MSC_VER its INCBIN(...) expands to a declaration only (incbin.h:357),
# leaving the definitions to somebody else. Nobody was providing them, so the
# MSVC link failed on every embedded asset.
#
# tools/gen_embedded.py is that somebody. It reads the same source files, the
# same asset paths and the same incbin layout, and writes a C file defining
# the symbols.
#
# Deliberately not enabled for GCC/Clang. Their inline-asm path works, costs
# no compile time, and swapping it for a 34 MB C array of the font would slow
# every clean build for no gain. The consequence is honest and worth stating:
# the generated path is exercised only where it is used, so the guard against
# it going wrong is the existing suite - the Lua modules must load and
# basic_settings.yml must parse, and both fail loudly if a byte is off.

function(kaiwa_add_embedded_assets target)
  if(NOT MSVC)
    return()
  endif()

  if(NOT ARGN)
    message(FATAL_ERROR "kaiwa_add_embedded_assets(${target}): no sources given")
  endif()

  find_package(Python3 COMPONENTS Interpreter REQUIRED)

  set(_out "${CMAKE_BINARY_DIR}/generated/${target}_embedded.c")
  set(_dep "${CMAKE_BINARY_DIR}/generated/${target}_embedded.d")

  # The assets are not all in the source tree: the Lua bytecode is compiled
  # into the build tree, the fonts and dictionaries are copied there, and
  # basic_settings.yml exists there only. That is also where the assembler
  # resolves them from on the GCC build - Ninja runs from the build root - so
  # the binary dir is the first root and the source dir only a fallback.
  add_custom_command(
    OUTPUT "${_out}"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/gen_embedded.py"
            --out "${_out}"
            --depfile "${_dep}"
            --incbin-header "${CMAKE_SOURCE_DIR}/src/kaiwa_core/cpp/incbin.h"
            --root "${CMAKE_BINARY_DIR}"
            --root "${CMAKE_SOURCE_DIR}"
            ${ARGN}
    DEPENDS ${ARGN} "${CMAKE_SOURCE_DIR}/tools/gen_embedded.py"
    DEPFILE "${_dep}"
    COMMENT "Embedding assets for ${target}"
    VERBATIM)

  set_source_files_properties("${_out}" PROPERTIES GENERATED TRUE)
  target_sources(${target} PRIVATE "${_out}")

  # Deliberately NOT adding src/kaiwa_core/cpp to the include path for incbin.h.
  # target_include_directories lands ahead of the directory-level
  # include_directories(include ... ${SRCDIR}) at
  # src/kaiwa_core/CMakeLists.txt:309, which orders include/ first on purpose:
  # cpp/luabind holds tripwire headers whose only content is
  #   #error "Use <luabind/lua_bind.hpp> instead of including from cpp tree"
  # Putting cpp/ first makes those win, and the whole luabind layer stops
  # compiling. The generator writes an absolute #include instead. (The
  # tripwires caught this the first time it was tried, which is what they are
  # for.)

  # The Lua bytecode has to exist before the generator reads it. DEPFILE keeps
  # later builds correct; this is what makes the first one correct.
  if(TARGET LuaBytecode)
    add_dependencies(${target} LuaBytecode)
  endif()
  if(TARGET Fonts)
    add_dependencies(${target} Fonts)
  endif()
  if(TARGET Dictionaries)
    add_dependencies(${target} Dictionaries)
  endif()
  if(TARGET BasicSettings)
    add_dependencies(${target} BasicSettings)
  endif()
endfunction()
