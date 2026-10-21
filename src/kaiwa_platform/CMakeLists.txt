# The platform boundary (spec 026, research R1).
#
# The only code in the tree that speaks to an operating system lives here:
# win32/ on Windows, linux/ on Linux, macos/ on macOS, posix/ for what Linux
# and macOS share (spec 028 T010), and common/ - the portable rules all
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
    common/install_rules.cc
    common/crashdump_rules.cc
    common/migration.cc
    common/fatal.cc
    common/tray_menu.cc
    common/session_rules.cc
    common/input_region.cc
    common/capture_mapping.cc
    common/hearing_audio.cc
)

# The portable half: what cpp_tests links on every system, with or without
# the applications.
# Services that need no window, so the tests can link them on every system:
# the system's side of the locale, and on Windows the UTF-16 helpers.
# On Linux also the single-instance lock and the command channel, which
# tests/cpp/platform/tst_instance_unix.cc runs two of, and the AppImage's
# desktop entry (tst_desktop_entry.cc). On both, where files live and the
# process's own path: the CLI, which ships with KaiwaLens and has no
# window, works on the application's files (spec 027 T008a).
if(WIN32)
  list(APPEND KAIWA_PLATFORM_COMMON win32/text_win32.cc win32/locale_win32.cc win32/desktop_win32.cc
       win32/process_win32.cc win32/child_win32.cc win32/locations_win32.cc common/locations.cc win32/install_win32.cc
       win32/known_folders_win32.cc win32/migration_win32.cc)
else()
  list(APPEND KAIWA_PLATFORM_COMMON posix/locale_posix.cc)
  if(APPLE)
    # macOS (spec 028): the POSIX lock, channel and process spawning Linux
    # uses, with the Library folders and a bundle's install mode.
    list(APPEND KAIWA_PLATFORM_COMMON posix/instance_unix.cc posix/process_posix.cc posix/child_posix.cc macos/locations_macos.cc
         common/locations.cc macos/install_macos.cc macos/migration_macos.cc macos/desktop_macos.cc
         macos/locale_macos.cc)
  elseif(NOT ANDROID)
    list(APPEND KAIWA_PLATFORM_COMMON posix/instance_unix.cc linux/desktop_entry.cc posix/process_posix.cc posix/child_posix.cc
         linux/locations_xdg.cc common/locations.cc linux/install_linux.cc linux/migration_linux.cc)
  endif()
endif()

add_library(kaiwa_platform_core STATIC ${KAIWA_PLATFORM_COMMON})
target_include_directories(kaiwa_platform_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(APPLE)
  # The learner's preferred languages (macos/locale_macos.cc, spec 032 T034).
  find_library(KAIWA_CORE_FOUNDATION CoreFoundation REQUIRED)
  target_link_libraries(kaiwa_platform_core PUBLIC ${KAIWA_CORE_FOUNDATION})
endif()
if(UNIX)
  find_package(Threads REQUIRED)
  target_link_libraries(kaiwa_platform_core PUBLIC Threads::Threads)
endif()
# The logger by name, as kaiwa_platform has it; the known folders (shell32,
# ole32) on Windows.
# The move's record (nlohmann_json) and its check (picosha2, in externals).
target_link_libraries(kaiwa_platform_core PRIVATE tinyLog nlohmann_json::nlohmann_json)
target_include_directories(kaiwa_platform_core SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/externals)
# The core's header-only util/self_path.hh: the executable's own path on
# every system, written once (spec 028 T007).
target_include_directories(kaiwa_platform_core PRIVATE ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include)
if(WIN32)
  target_link_libraries(kaiwa_platform_core PRIVATE shell32 ole32 advapi32)
endif()
target_compile_features(kaiwa_platform_core PUBLIC cxx_std_23)
set_target_properties(kaiwa_platform_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
kaiwa_strict_warnings(kaiwa_platform_core)

# The build tree marks itself, so a build run from here keeps its files
# beside the binary (common/locations_process.hh) on every system, the
# CLI's included; the packages and the installers leave it out (spec 026
# LocationSet, spec 027 T002, T008a).
file(WRITE "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/.kaiwa-build-tree"
     "A KaiwaLens build tree: files stay beside the binaries (spec 026 LocationSet, spec 027).\n")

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
        win32/screen_stream_win32.cc
        win32/overlay_win32.cc
        win32/display_win32.cc
        win32/speech_sapi.cc
        win32/hearing_win32.cc
        win32/instance_win32.cc
        win32/prompt_win32.cc
        win32/icon_win32.cc
        win32/crashdump_win32.cc
        win32/telemetry_win32.cc
        common/session_report.cc
    )
    # dwmapi: hearing tells a window on another virtual desktop by DWMWA_CLOAKED;
    # mmdevapi: its ActivateAudioInterfaceAsync (process loopback).
    # pdh: telemetry_win32.cc, Debug builds only; a build without it imports nothing from pdh.dll.
    set(KAIWA_PLATFORM_OS_LIBS user32 gdi32 shell32 wtsapi32 comctl32 ole32 sapi dbghelp dwmapi mmdevapi d3d11 dxgi pdh)
  elseif(UNIX AND NOT APPLE AND NOT ANDROID)
    # X11 (US3): key grabs, XShm capture, XShape click-through, the
    # pointer. Wayland (US4): the ScreenCast and GlobalShortcuts portals
    # over the session bus, frames from PipeWire (dlopen'd). Stand-ins
    # (unavailable_*) for the rest until their story: they say so in the
    # log, never pretend.
    set(KAIWA_PLATFORM_OS
        linux/platform_linux.cc
        linux/x11_common.cc
        linux/x11_hotkeys.cc
        linux/x11_capture.cc
        linux/screen_stream_x11.cc
        linux/overlay_x11.cc
        linux/display_x11.cc
        linux/dbus.cc
        linux/portal.cc
        linux/portal_screencast.cc
        linux/portal_globalshortcuts.cc
        linux/pipewire_stream.cc
        linux/sni_tray.cc
        linux/x11_clipboard.cc
        linux/session_lock_logind.cc
        linux/speechd.cc
        common/hearing_unsupported.cc
        linux/prompt_linux.cc
        posix/crashdump_posix.cc
        common/session_report.cc
        common/telemetry_unsupported.cc
        # Needs the application's kEmbeddedIcons: kaiwa_embed_icon().
        linux/icon_linux.cc
    )
  elseif(APPLE)
    # macOS (spec 028 T011, contracts/platform-macos.md): Objective-C++
    # where a service speaks to AppKit, with ARC. Each service a stand-in
    # until its task, saying so in the log and the session report. OBJCXX is
    # enabled at the top level.
    set(KAIWA_PLATFORM_OS
        macos/platform_macos.mm
        macos/hotkeys_macos.mm
        macos/capture_macos.mm
        macos/screen_stream_macos.mm
        macos/hearing_macos.mm
        macos/overlay_macos.mm
        macos/display_macos.mm
        macos/tray_macos.mm
        macos/clipboard_macos.mm
        macos/session_lock_macos.mm
        macos/speech_avfoundation.mm
        macos/prompt_macos.mm
        macos/icon_macos.cc
        posix/crashdump_posix.cc
        common/session_report.cc
        common/telemetry_unsupported.cc
    )
    set_source_files_properties(${KAIWA_PLATFORM_OS} PROPERTIES COMPILE_OPTIONS "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
    find_library(KAIWA_APPKIT AppKit REQUIRED)
    find_library(KAIWA_COREFOUNDATION CoreFoundation REQUIRED)
    find_library(KAIWA_USERNOTIFICATIONS UserNotifications REQUIRED)
    find_library(KAIWA_CARBON Carbon REQUIRED)
    find_library(KAIWA_SCREENCAPTUREKIT ScreenCaptureKit REQUIRED)
    find_library(KAIWA_COREGRAPHICS CoreGraphics REQUIRED)
    # Speech (macos/speech_avfoundation.mm, spec 032 T033).
    find_library(KAIWA_AVFOUNDATION AVFoundation REQUIRED)
    find_library(KAIWA_COREMEDIA CoreMedia REQUIRED)
    # Frame pixels of the screen stream (macos/screen_stream_macos.mm, spec 067).
    find_library(KAIWA_COREVIDEO CoreVideo REQUIRED)
    set(KAIWA_PLATFORM_OS_LIBS ${KAIWA_APPKIT} ${KAIWA_COREFOUNDATION} ${KAIWA_USERNOTIFICATIONS} ${KAIWA_CARBON}
        ${KAIWA_SCREENCAPTUREKIT} ${KAIWA_COREGRAPHICS} ${KAIWA_COREMEDIA} ${KAIWA_COREVIDEO} ${KAIWA_AVFOUNDATION})
  endif()
  if(UNIX AND NOT APPLE AND NOT ANDROID)
    find_package(X11 REQUIRED)
    if(NOT TARGET X11::xcb OR NOT TARGET X11::Xext OR NOT TARGET X11::Xfixes)
      message(FATAL_ERROR "The Linux platform needs libX11, libXext, libXfixes and libxcb (their -dev packages)")
    endif()
    # libdbus-1: the tray, notifications, portals (research R7).
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(DBUS1 REQUIRED IMPORTED_TARGET dbus-1)
    # PipeWire: headers only (its types and the SPA pod builder, all inline);
    # the library is opened at run time (linux/pipewire_stream.cc), so the
    # packages do not depend on it and an X11 desktop never loads it.
    pkg_check_modules(PIPEWIRE REQUIRED libpipewire-0.3)
    set(KAIWA_PLATFORM_OS_LIBS X11::X11 X11::Xext X11::Xfixes X11::xcb PkgConfig::DBUS1 ${CMAKE_DL_LIBS})
  endif()
  if(KAIWA_PLATFORM_OS)
    add_library(kaiwa_platform STATIC ${KAIWA_PLATFORM_OS})
    # glfw by name: its target is defined by src/kaiwa_app, after this
    # directory; CMake resolves the name when it generates.
    target_link_libraries(kaiwa_platform PUBLIC kaiwa_platform_core PRIVATE glfw tinyLog ${KAIWA_PLATFORM_OS_LIBS})
    target_compile_definitions(kaiwa_platform PRIVATE ${KAIWA_TELEMETRY_DEFINITION})
    target_include_directories(kaiwa_platform SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/externals)
    if(PIPEWIRE_FOUND)
      target_include_directories(kaiwa_platform SYSTEM PRIVATE ${PIPEWIRE_INCLUDE_DIRS})
    endif()
    kaiwa_strict_warnings(kaiwa_platform)
    # The hearing probe (spec 065 T032): built only when asked for,
    # `cmake --build <tree> --target hearing_probe`.
    add_executable(hearing_probe EXCLUDE_FROM_ALL ${CMAKE_SOURCE_DIR}/tools/hearing_probe.cc)
    target_link_libraries(hearing_probe PRIVATE kaiwa_platform tinyLog)
  endif()
endif()
