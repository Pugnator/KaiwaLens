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

add_library(kaiwa_platform STATIC ${KAIWA_PLATFORM_COMMON})
target_include_directories(kaiwa_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(kaiwa_platform PUBLIC cxx_std_23)
# Linked into the shared test binary and, later, into both applications.
set_target_properties(kaiwa_platform PROPERTIES POSITION_INDEPENDENT_CODE ON)
