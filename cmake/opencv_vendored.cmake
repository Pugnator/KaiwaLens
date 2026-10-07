# ─── OpenCV, built from source in ISOLATION and linked statically ────────
#
# WHY (#330 fallout): OpenCV was the last heavyweight dependency taken from
# the MSYS2 prefix, and it cost more than it looked. A pinned package MSYS2
# could prune at any time; version-suffixed DLL names (-412 vs -500)
# hardcoded in a copy list; an OpenEXR/Imath chain that renames most
# minors; and a `pacman -S opencv` that upgraded one package out of its
# dependency closure and left OCR unable to load at all.
#
# Measured before deciding: the OCR path uses 28 cv:: symbols - roughly
# fifteen real operations - and shipped ~22 MB of OpenCV plus ~11 MB of
# codec chain to get them. Everything else this project needs is already a
# submodule, so OpenCV was the odd one out rather than the rule.
#
# WHY A SUPERBUILD rather than FetchContent + add_subdirectory: OpenCV's
# CMake is not written to be embedded. Adding it as a subdirectory rewrites
# global state - the first attempt forced BUILD_SHARED_LIBS into the cache
# and quietly turned libxml2, curl, sqlite3 and SQLiteCpp static, after
# which kaiwa_core failed to link with no diagnostic at all. Scoping those
# to normal variables fixed that one and curl still failed the same silent
# way. So OpenCV gets its own CMake invocation, its own binary dir and its
# own install prefix, and we consume the RESULT through find_package. No
# variable of ours reaches it and none of its reaches us.
#
# The build is minutes, not seconds, which is why this is behind an option
# (KAIWA_VENDOR_OPENCV). It runs once and is skipped whenever the install
# prefix already carries a matching OpenCVConfig.cmake.
#
# CI NOTE: that skip is the whole caching story. A runner only has to
# restore ${CMAKE_BINARY_DIR}/vendored-opencv/install - not the source,
# not the OpenCV build tree - and everything below is skipped outright.
# Key such a cache on KAIWA_OPENCV_VERSION and on this file, since the
# flags below decide what the install contains.

set(KAIWA_OPENCV_VERSION "5.0.0" CACHE STRING "Vendored OpenCV version")
set(KAIWA_OPENCV_SHA256 "b0528f5a1d379d59d4701cb28c36e22214cc51cf64594e5b56f2d3e6c0233095"
    CACHE STRING "SHA256 of the vendored OpenCV source tarball")

set(_ocv_root    "${CMAKE_BINARY_DIR}/vendored-opencv")
set(_ocv_tarball "${_ocv_root}/opencv-${KAIWA_OPENCV_VERSION}.tar.gz")
set(_ocv_src     "${_ocv_root}/src/opencv-${KAIWA_OPENCV_VERSION}")
set(_ocv_build   "${_ocv_root}/build")
set(_ocv_prefix  "${_ocv_root}/install")

# Only what src/kaiwa_app includes. geometry is where OpenCV 5 moved
# contourArea/minAreaRect/boundingRect/getPerspectiveTransform; on 4.x
# they live in imgproc and the module does not exist.
if(KAIWA_OPENCV_VERSION VERSION_GREATER_EQUAL 5.0)
  set(_ocv_modules "core,imgproc,imgcodecs,geometry")
else()
  set(_ocv_modules "core,imgproc,imgcodecs")
endif()

if(NOT EXISTS "${_ocv_prefix}/OpenCVConfig.cmake"
   AND NOT EXISTS "${_ocv_prefix}/lib/cmake/opencv5/OpenCVConfig.cmake"
   AND NOT EXISTS "${_ocv_prefix}/lib/cmake/opencv4/OpenCVConfig.cmake"
   AND NOT EXISTS "${_ocv_prefix}/x64/mingw/staticlib/OpenCVConfig.cmake")

  file(MAKE_DIRECTORY "${_ocv_root}/src")

  if(NOT EXISTS "${_ocv_src}/CMakeLists.txt")
    message(STATUS "OpenCV: downloading ${KAIWA_OPENCV_VERSION} source")
    # A stall fails after a minute without a byte. With no timeout at all a
    # stalled network held the Mac's configure here for 90 minutes on a
    # 0-byte tarball (2026-10-07); an overall limit would cut off a slow
    # but healthy download of the largest source we fetch.
    file(DOWNLOAD
      "https://github.com/opencv/opencv/archive/refs/tags/${KAIWA_OPENCV_VERSION}.tar.gz"
      "${_ocv_tarball}"
      EXPECTED_HASH "SHA256=${KAIWA_OPENCV_SHA256}"
      SHOW_PROGRESS
      INACTIVITY_TIMEOUT 60
      STATUS _ocv_dl)
    list(GET _ocv_dl 0 _ocv_dl_code)
    if(NOT _ocv_dl_code EQUAL 0)
      list(GET _ocv_dl 1 _ocv_dl_msg)
      message(FATAL_ERROR "OpenCV source download failed: ${_ocv_dl_msg}")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${_ocv_tarball}" DESTINATION "${_ocv_root}/src")
  endif()

  message(STATUS "OpenCV: configuring ${KAIWA_OPENCV_VERSION} (static; modules: ${_ocv_modules})")
  # A separate CMake run inherits none of ours: on macOS it must build for
  # the same architecture, deployment target and SDK, or the static
  # libraries link with warnings or not at all (spec 028 T005).
  # Through an initial cache, not -D: CMAKE_OSX_ARCHITECTURES is a list,
  # and "-D...=arm64;x86_64" appended to a list splits into two arguments,
  # so the universal release built OpenCV for arm64 alone (2026-10-07).
  set(_ocv_apple_args)
  if(APPLE)
    set(_ocv_initial "")
    foreach(_ocv_var CMAKE_OSX_ARCHITECTURES CMAKE_OSX_DEPLOYMENT_TARGET CMAKE_OSX_SYSROOT)
      if(${_ocv_var})
        string(APPEND _ocv_initial "set(${_ocv_var} \"${${_ocv_var}}\" CACHE STRING \"\")\n")
      endif()
    endforeach()
    # One build for two architectures: OpenCV's per-CPU code (KleidiCV's
    # -mcpu=armv8-a, the SIMD dispatch, libpng's NEON filters) assumes one,
    # and the x86_64 slice failed on each in turn. The OCR path calls almost
    # nothing of OpenCV's any more (spec 019), so the SIMD costs nothing.
    list(LENGTH CMAKE_OSX_ARCHITECTURES _ocv_arch_count)
    if(_ocv_arch_count GREATER 1)
      string(APPEND _ocv_initial "set(WITH_KLEIDICV OFF CACHE BOOL \"\")\n"
                                 "set(ENABLE_NEON OFF CACHE BOOL \"\")\n"
                                 "set(PNG_ARM_NEON off CACHE STRING \"\")\n"
                                 "set(CPU_BASELINE \"\" CACHE STRING \"\")\n"
                                 "set(CPU_DISPATCH \"\" CACHE STRING \"\")\n")
    endif()
    file(WRITE "${_ocv_root}/apple-cache.cmake" "${_ocv_initial}")
    set(_ocv_apple_args -C "${_ocv_root}/apple-cache.cmake")
  endif()
  # Codecs: PNG only, from OpenCV's own bundled copy. imdecode/imencode
  # handle screenshots and the test fixtures, both PNG; every other decoder
  # drags a library we would then have to ship and keep in step, which is
  # the problem being solved.
  execute_process(
    COMMAND ${CMAKE_COMMAND}
      -S "${_ocv_src}" -B "${_ocv_build}" -G "${CMAKE_GENERATOR}"
      -DCMAKE_BUILD_TYPE=Release
      -DCMAKE_INSTALL_PREFIX=${_ocv_prefix}
      -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
      -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
      # Our compiler cache has to be handed over explicitly: this is a
      # separate CMake invocation, so it inherits nothing from ours, and
      # without these two the single biggest compile in the tree is the
      # one thing ccache never sees.
      -DCMAKE_C_COMPILER_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER}
      -DCMAKE_CXX_COMPILER_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER}
      ${_ocv_apple_args}
      -DBUILD_LIST=${_ocv_modules}
      -DBUILD_SHARED_LIBS=OFF
      -DWITH_PNG=ON -DBUILD_PNG=ON -DBUILD_ZLIB=ON
      -DWITH_JPEG=OFF -DWITH_TIFF=OFF -DWITH_WEBP=OFF -DWITH_OPENJPEG=OFF
      -DWITH_JASPER=OFF -DWITH_OPENEXR=OFF -DWITH_AVIF=OFF -DWITH_GIF=OFF
      -DWITH_IMGCODEC_HDR=OFF -DWITH_IMGCODEC_SUNRASTER=OFF
      -DWITH_IMGCODEC_PXM=OFF -DWITH_IMGCODEC_PFM=OFF
      -DWITH_TBB=OFF -DWITH_IPP=OFF -DWITH_OPENMP=OFF -DWITH_PTHREADS_PF=OFF
      -DWITH_PROTOBUF=OFF -DWITH_ADE=OFF -DWITH_EIGEN=OFF -DWITH_LAPACK=OFF
      -DWITH_QUIRC=OFF -DWITH_FFMPEG=OFF -DWITH_MSMF=OFF -DWITH_DSHOW=OFF
      -DWITH_GSTREAMER=OFF -DWITH_OPENCL=OFF -DWITH_CUDA=OFF -DWITH_VULKAN=OFF
      -DWITH_OPENGL=OFF -DWITH_WIN32UI=OFF
      -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF
      -DBUILD_DOCS=OFF -DBUILD_opencv_apps=OFF -DBUILD_JAVA=OFF
      -DBUILD_opencv_python2=OFF -DBUILD_opencv_python3=OFF
      # OpenCV probes for Python AND numpy even with the bindings off, and
      # prints a ModuleNotFoundError traceback when numpy is absent. We
      # build no bindings, so skip the detection rather than let a
      # non-problem look like a failure.
      -DOPENCV_PYTHON_SKIP_DETECTION=ON
      -DBUILD_opencv_python_bindings_generator=OFF
      -DBUILD_opencv_python_tests=OFF
      -DBUILD_ITT=OFF -DOPENCV_ENABLE_NONFREE=OFF
      -DINSTALL_C_EXAMPLES=OFF -DINSTALL_PYTHON_EXAMPLES=OFF
    RESULT_VARIABLE _ocv_cfg
    OUTPUT_VARIABLE _ocv_cfg_out
    ERROR_VARIABLE _ocv_cfg_err)
  # Quiet on success, but KEPT: this used to be OUTPUT_QUIET, so the one
  # moment the output mattered was the one moment it had been discarded -
  # while the message below pointed at a directory containing nothing.
  if(NOT _ocv_cfg EQUAL 0)
    file(WRITE "${_ocv_root}/configure.log" "${_ocv_cfg_out}\n${_ocv_cfg_err}")
    message(FATAL_ERROR
      "OpenCV configure failed (${_ocv_cfg}). Full output: ${_ocv_root}/configure.log")
  endif()

  message(STATUS "OpenCV: building ${KAIWA_OPENCV_VERSION} - 15-25 min the first time, "
                 "then cached in ${_ocv_prefix}")
  message(STATUS "OpenCV: the [n/m] lines below are this build, not ours")
  # Deliberately NOT quiet. The generator's own progress is the only signal
  # that a quarter of an hour of silence is work rather than a hang, and
  # "it looked frozen" is the report this produced.
  execute_process(
    COMMAND ${CMAKE_COMMAND} --build "${_ocv_build}" --target install --parallel
    RESULT_VARIABLE _ocv_bld)
  if(NOT _ocv_bld EQUAL 0)
    message(FATAL_ERROR "OpenCV build failed (${_ocv_bld}); build tree: ${_ocv_build}")
  endif()
endif()

# Consume the finished install exactly like any other OpenCV: same
# variables, same targets, so nothing downstream knows the difference.
#
# Point at the CONCRETE config, not the prefix root. The root
# OpenCVConfig.cmake is a dispatcher that computes OpenCV_ARCH and
# OpenCV_RUNTIME and forwards to the real one; on this toolchain it
# cannot work the runtime out and answers OpenCV_FOUND=FALSE, and because
# CMake stops at the first config it finds, the working one below it is
# never reached. The directory holding OpenCVModules.cmake is the real
# one, whatever layout the installer chose.
file(GLOB_RECURSE _ocv_modules_cmake "${_ocv_prefix}/*/OpenCVModules.cmake")
if(_ocv_modules_cmake)
  list(GET _ocv_modules_cmake 0 _ocv_cfg_file)
  get_filename_component(_ocv_cfg_dir "${_ocv_cfg_file}" DIRECTORY)
else()
  message(FATAL_ERROR "Vendored OpenCV installed but no OpenCVModules.cmake under ${_ocv_prefix}")
endif()

set(OpenCV_DIR "${_ocv_cfg_dir}" CACHE PATH "Vendored OpenCV install" FORCE)
find_package(OpenCV REQUIRED NO_DEFAULT_PATH PATHS "${_ocv_cfg_dir}")

# OpenCVConfig.cmake can hand back OpenCV_FOUND=TRUE with an EMPTY
# OpenCV_INCLUDE_DIRS. It builds one candidate path, checks EXISTS, and on
# failure skips it and continues - then writes that empty value into every
# imported target's INTERFACE_INCLUDE_DIRECTORIES. So neither the variable
# nor linking opencv_core supplies an include, and nothing complains until
# a compile much later reports "opencv2/core.hpp: No such file", which is
# how this presented on a from-scratch build.
#
# We installed the headers, so we know where they are. If the config lost
# them, restore them; if they are genuinely absent, say so HERE rather
# than several minutes into the build.
if(NOT OpenCV_INCLUDE_DIRS)
  if(EXISTS "${_ocv_prefix}/include/opencv2")
    set(OpenCV_INCLUDE_DIRS "${_ocv_prefix}/include")
    message(STATUS "OpenCV: config reported no include dir; using ${OpenCV_INCLUDE_DIRS}")
    # The variable alone is not enough: consumers that only link the
    # imported targets would still compile without an include path.
    foreach(_ocv_target ${OpenCV_LIBS})
      if(TARGET ${_ocv_target})
        set_property(TARGET ${_ocv_target} APPEND PROPERTY
                     INTERFACE_INCLUDE_DIRECTORIES "${OpenCV_INCLUDE_DIRS}")
      endif()
    endforeach()
  else()
    message(FATAL_ERROR
      "Vendored OpenCV has no usable include directory: expected "
      "${_ocv_prefix}/include/opencv2. Delete ${_ocv_root} and reconfigure.")
  endif()
endif()

# Static OpenCV means no OpenCV DLLs to ship, and no codec chain behind
# them - the copy list that broke on the 4->5 move has nothing left to get
# wrong.
set(KAIWA_OPENCV_IS_STATIC TRUE)
message(STATUS "OpenCV: vendored ${OpenCV_VERSION} (static) at ${_ocv_prefix}")
