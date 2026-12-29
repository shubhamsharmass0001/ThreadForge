cmake_minimum_required(VERSION 3.20)

project(ThreadForge
    VERSION 1.0.0
    DESCRIPTION "High-Performance C++20 Concurrent Task Scheduling Engine"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(THREADFORGE_BUILD_EXAMPLES "Build example programs" ON)
option(THREADFORGE_BUILD_TESTS "Build GoogleTest unit/integration/stress tests" ON)
option(THREADFORGE_BUILD_BENCHMARKS "Build Google Benchmark and CSV/JSON benchmark runners" ON)
option(THREADFORGE_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(THREADFORGE_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(THREADFORGE_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
set(THREADFORGE_REFERENCE_REPO "" CACHE PATH "Optional path to local andreacasalino/Cpp-Thread-Pool clone for benchmark comparison")

if(THREADFORGE_ENABLE_ASAN AND THREADFORGE_ENABLE_TSAN)
    message(FATAL_ERROR "ASan and TSan cannot be enabled simultaneously.")
endif()

find_package(Threads REQUIRED)

add_library(threadforge
    src/types.cpp
    src/cancellation.cpp
    src/metrics.cpp
    src/thread_pool.cpp
)
add_library(ThreadForge::threadforge ALIAS threadforge)

target_include_directories(threadforge
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(threadforge PUBLIC Threads::Threads)

if(MSVC)
    target_compile_options(threadforge PUBLIC /W4 /permissive- /Zc:__cplusplus)
else()
    target_compile_options(threadforge PUBLIC -Wall -Wextra -Wpedantic -Wconversion)
endif()

# Sanitizers (GCC/Clang; MSVC supports /fsanitize=address)
function(threadforge_apply_sanitizers target)
    if(MSVC)
        if(THREADFORGE_ENABLE_ASAN)
            target_compile_options(${target} PRIVATE /fsanitize=address)
        endif()
    else()
        set(san_flags "")
        if(THREADFORGE_ENABLE_ASAN)
            list(APPEND san_flags -fsanitize=address -fno-omit-frame-pointer)
        endif()
        if(THREADFORGE_ENABLE_TSAN)
            list(APPEND san_flags -fsanitize=thread -fno-omit-frame-pointer)
        endif()
        if(THREADFORGE_ENABLE_UBSAN)
            list(APPEND san_flags -fsanitize=undefined -fno-omit-frame-pointer)
        endif()
        if(san_flags)
            target_compile_options(${target} PUBLIC ${san_flags})
            target_link_options(${target} PUBLIC ${san_flags})
        endif()
    endif()
endfunction()

threadforge_apply_sanitizers(threadforge)

if(THREADFORGE_BUILD_EXAMPLES)
    add_executable(example_basic examples/basic_usage.cpp)
    target_link_libraries(example_basic PRIVATE threadforge)

    add_executable(example_work_stealing examples/work_stealing_demo.cpp)
    target_link_libraries(example_work_stealing PRIVATE threadforge)

    add_executable(example_cancellation examples/cancellation_and_deadlines.cpp)
    target_link_libraries(example_cancellation PRIVATE threadforge)
endif()

if(THREADFORGE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(THREADFORGE_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

include(GNUInstallDirs)
install(TARGETS threadforge
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/threadforge DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
