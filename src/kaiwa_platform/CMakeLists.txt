# The platform boundary (spec 026, research R1).
#
# The only code in the tree that speaks to an operating system lives here:
# win32/ on Windows, linux/ on Linux, and common/ - the portable rules both
# share (hotkey combos, the command channel's grammar, where files live,
# the event queue) - which is what cpp_tests checks on every system.
# tools/check_platform_boundary.py fails on OS code anywhere else.
#
# The headers under include/kaiwa/platform name no OS type; the one handle
# they share with the applications is GLFW's window.

set(KAIWA_PLATFORM_COMMON
    common/events.cc
    common/combo.cc
    common/command.cc
    common/locations_rules.cc
    common/tray_menu.cc
    common/session_rules.cc
)

# The portable half: what cpp_tests links on every system, with or without
# the applications.
# Services that need no window, so the tests can link them on every system:
# the system's side of the locale, and on Windows the UTF-16 helpers.
if(WIN32)
  list(APPEND KAIWA_PLATFORM_COMMON win32/text_win32.cc win32/locale_win32.cc)
else()
  list(APPEND KAIWA_PLATFORM_COMMON linux/locale_posix.cc)
endif()

add_library(kaiwa_platform_core STATIC ${KAIWA_PLATFORM_COMMON})
target_include_directories(kaiwa_platform_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(kaiwa_platform_core PUBLIC cxx_std_23)
set_target_properties(kaiwa_platform_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The operating system's half, for the applications. Services move in one
# at a time (T013 on): each Windows implementation is today's code moved,
# each Linux one arrives with its story.
if(KAIWA_LENS_WITH_APP)
  if(WIN32)
    set(KAIWA_PLATFORM_OS
        win32/platform_win32.cc
        win32/tray_win32.cc
        win32/clipboard_win32.cc
        win32/session_lock_win32.cc
        win32/hotkeys_win32.cc
        win32/capture_win32.cc
        win32/overlay_win32.cc
        win32/display_win32.cc
        win32/speech_sapi.cc
        win32/instance_win32.cc
        win32/process_win32.cc
        win32/prompt_win32.cc
        win32/icon_win32.cc
    )
    set(KAIWA_PLATFORM_OS_LIBS user32 gdi32 shell32 wtsapi32 comctl32 ole32 sapi)
  endif()
  if(KAIWA_PLATFORM_OS)
    add_library(kaiwa_platform STATIC ${KAIWA_PLATFORM_OS})
    # glfw by name: its target is defined by src/kaiwa_app, after this
    # directory; CMake resolves the name when it generates.
    target_link_libraries(kaiwa_platform PUBLIC kaiwa_platform_core PRIVATE glfw tinyLog ${KAIWA_PLATFORM_OS_LIBS})
    target_include_directories(kaiwa_platform PRIVATE ${CMAKE_SOURCE_DIR}/externals)
  endif()
endif()
