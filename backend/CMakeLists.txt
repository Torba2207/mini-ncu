cmake_minimum_required(VERSION 3.20)
project(mini-ncu LANGUAGES CXX)

option(NCU_SANITIZE "Enable ASan + UBSan in Debug builds" OFF)
option(NCU_TSAN "Enable TSan in Debug builds" OFF)
option(NCU_BUILD_TESTS "Build unit tests (downloads GoogleTest)" ON)
if(NCU_SANITIZE AND NCU_TSAN)
    message(FATAL_ERROR "NCU_SANITIZE and NCU_TSAN cannot be combined: ASan and TSan are incompatible")
endif()

find_package(Threads REQUIRED)

include(FetchContent)
# Plain HTTP only: do not pick up TLS and compression libraries that happen to be installed.
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.69.0
    GIT_SHALLOW TRUE
)
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(httplib nlohmann_json)

# Warnings for our own targets only. Always linked as PRIVATE.
add_library(ncu_warnings INTERFACE)
target_compile_options(ncu_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)

# Everything except networking: model, protocol, simulator and REST logic.
add_library(ncu_core STATIC
    src/alarm_manager.cpp
    src/api.cpp
    src/broadcaster.cpp
    src/card_factory.cpp
    src/node_monitor.cpp
    src/protocol.cpp
    src/serialization.cpp
    src/simulator.cpp
)
# PUBLIC: the headers of ncu_core need C++23, the include path, threads and JSON, so its users need them too.
target_compile_features(ncu_core PUBLIC cxx_std_23)
target_include_directories(ncu_core PUBLIC include)
target_link_libraries(ncu_core PUBLIC Threads::Threads nlohmann_json::nlohmann_json PRIVATE ncu_warnings)

if(NCU_SANITIZE)
    set(NCU_SANITIZER_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)
elseif(NCU_TSAN)
    set(NCU_SANITIZER_FLAGS -fsanitize=thread -fno-omit-frame-pointer)
endif()
if(NCU_SANITIZER_FLAGS)
    # PUBLIC: everything linked with ncu_core must use the same sanitizer.
    target_compile_options(ncu_core PUBLIC "$<$<CONFIG:Debug>:${NCU_SANITIZER_FLAGS}>")
    target_link_options(ncu_core PUBLIC "$<$<CONFIG:Debug>:${NCU_SANITIZER_FLAGS}>")
endif()

add_executable(mini-ncu src/main.cpp src/http_server.cpp)
target_link_libraries(mini-ncu PRIVATE ncu_core ncu_warnings httplib::httplib)

if(NCU_BUILD_TESTS)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.17.0
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(googletest)

    enable_testing()
    add_executable(ncu_tests tests/api_test.cpp tests/events_test.cpp tests/protocol_test.cpp)
    target_link_libraries(ncu_tests PRIVATE ncu_core ncu_warnings GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(ncu_tests)
endif()
