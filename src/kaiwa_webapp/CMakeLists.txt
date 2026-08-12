cmake_minimum_required(VERSION 3.21)

project(KAIWA_WEBAPP LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Crow requires threading support
find_package(Threads REQUIRED)
find_package(OpenSSL)

set(KAIWA_MINIAPP_ENABLE_TLS OFF)
if(OpenSSL_FOUND)
    set(KAIWA_MINIAPP_ENABLE_TLS ON)
else()
    message(WARNING "OpenSSL not found – building miniapp_server without HTTPS support")
endif()

# Webapp sources
set(WEBAPP_SOURCES
    miniapp_server.cc
    http_server.cc
    miniapp_handler.cc
    core_wrapper.cc
    json_helpers.cc
    request_parser.cc
    lookup_handler.cc
    word_info_handler.cc
)

set(WEBAPP_HEADERS
    http_server.hpp
    miniapp_handler.hpp
    core_wrapper.hpp
    json_helpers.hpp
    request_parser.hpp
    lookup_handler.hpp
    word_info_handler.hpp
    models.hpp
    log_wrapper.hpp
)

# Standalone executable for the web application server
add_executable(KAIWA_WEBAPP ${WEBAPP_SOURCES} ${WEBAPP_HEADERS})

# Set output name
set_target_properties(KAIWA_WEBAPP PROPERTIES OUTPUT_NAME "miniapp_server")

# Include directories
target_include_directories(KAIWA_WEBAPP PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}  # For local headers
    ${CMAKE_CURRENT_SOURCE_DIR}/Crow/include  # For Crow framework headers
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include  # For kaiwalens.hpp
    ${CMAKE_SOURCE_DIR}/externals/logger  # For logger/log.hpp
    ${CMAKE_SOURCE_DIR}/externals/asio/asio/include  # For ASIO (Crow dependency)
)

# Link dependencies
target_link_libraries(KAIWA_WEBAPP PUBLIC
    KAIWA_CORE  # Dictionary and NLP functionality
    tinyLog     # Logging
    Threads::Threads  # Threading support for Crow
)

if(KAIWA_MINIAPP_ENABLE_TLS)
    target_link_libraries(KAIWA_WEBAPP PUBLIC OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(KAIWA_WEBAPP PRIVATE CROW_ENABLE_SSL)
endif()

# Add Windows socket library for ASIO/Crow networking
if(WIN32)
    target_link_libraries(KAIWA_WEBAPP PRIVATE ws2_32 mswsock)
endif()

# Compiler flags for Crow.
# The ASIO_HAS_* set was global until #293; it is scoped here now, because
# these two targets are the only ones that include asio. They are feature
# assertions for compilers that predate C++11 detection and are almost
# certainly redundant under C++20 — kept rather than dropped because this
# target is UNIX-only and cannot be built here to prove it.
target_compile_definitions(KAIWA_WEBAPP PRIVATE
    CROW_ENABLE_DEBUG  # Enable debug mode in development
    ASIO_STANDALONE    # Use standalone ASIO (no Boost)
    ASIO_HAS_STD_ADDRESSOF
    ASIO_HAS_STD_ARRAY
    ASIO_HAS_CSTDINT
    ASIO_HAS_STD_SHARED_PTR
    ASIO_HAS_STD_TYPE_TRAITS
    ASIO_HAS_VARIADIC_TEMPLATES
    ASIO_HAS_STD_FUNCTION
    ASIO_HAS_STD_CHRONO
)

# Separate debug and release outputs
separate_release_and_debug(KAIWA_WEBAPP)

# Test executable
add_executable(miniapp_test 
    miniapp_test.cc
    core_wrapper.cc  # Add implementation files
    json_helpers.cc
)
target_include_directories(miniapp_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/Crow/include  # For Crow framework headers
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include
    ${CMAKE_SOURCE_DIR}/externals/logger
    ${CMAKE_SOURCE_DIR}/externals/asio/asio/include
)
target_link_libraries(miniapp_test PRIVATE 
    KAIWA_CORE 
    tinyLog
    Threads::Threads
)
target_compile_definitions(miniapp_test PRIVATE
    ASIO_STANDALONE
    ASIO_HAS_STD_ADDRESSOF
    ASIO_HAS_STD_ARRAY
    ASIO_HAS_CSTDINT
    ASIO_HAS_STD_SHARED_PTR
    ASIO_HAS_STD_TYPE_TRAITS
    ASIO_HAS_VARIADIC_TEMPLATES
    ASIO_HAS_STD_FUNCTION
    ASIO_HAS_STD_CHRONO
)
if(KAIWA_MINIAPP_ENABLE_TLS)
    target_link_libraries(miniapp_test PRIVATE OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(miniapp_test PRIVATE CROW_ENABLE_SSL)
endif()
if(WIN32)
    target_link_libraries(miniapp_test PRIVATE ws2_32 mswsock)
endif()
separate_release_and_debug(miniapp_test)

# Install static assets
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/public/
        DESTINATION ${CMAKE_BINARY_DIR}/bin/public
        FILES_MATCHING
        PATTERN "*.html"
        PATTERN "*.js"
        PATTERN "*.css"
)

message(STATUS "Configured Telegram Mini App module with Crow HTTP server")
