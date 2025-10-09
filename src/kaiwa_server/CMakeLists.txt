cmake_minimum_required(VERSION 3.21)

project(KAIWA_SERVER LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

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

add_definitions(-DCROW_ENABLE_DEBUG)
set(JWT_BUILD_EXAMPLES OFF)
set(CPP_JWT_BUILD_TESTS OFF)
add_subdirectory(jwt-cpp)
add_subdirectory(Crow)

set(CPPSRC
  server.cc    
)

add_executable(KAIWA_SERVER ${CPPSRC})
SET(CMAKE_EXE_LINKER_FLAGS  "${CMAKE_EXE_LINKER_FLAGS} -Wl,--build-id")
separate_release_and_debug(KAIWA_SERVER)
set_target_properties(KAIWA_SERVER PROPERTIES OUTPUT_NAME "kaiwa_server")

target_link_libraries(KAIWA_SERVER PUBLIC 
    KAIWA_CORE 
    tinyLog 
    Crow::Crow 
    jwt-cpp 
    ssl 
    libcurl 
    $<$<PLATFORM_ID:Windows>:ws2_32>
    $<$<PLATFORM_ID:Windows>:mswsock>
)
