include(FetchContent)

FetchContent_Declare(
    googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.8.3
)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googlebenchmark)

add_executable(threadforge_gbench bench_threadforge.cpp)
target_link_libraries(threadforge_gbench PRIVATE threadforge benchmark::benchmark)

add_executable(threadforge_bench_report bench_report.cpp)
target_link_libraries(threadforge_bench_report PRIVATE threadforge)
if(WIN32)
    target_link_libraries(threadforge_bench_report PRIVATE psapi)
endif()

if(THREADFORGE_REFERENCE_REPO AND EXISTS "${THREADFORGE_REFERENCE_REPO}/src/CppThreadPool/CppThreadPool.hxx")
    message(STATUS "Enabling reference Cpp-Thread-Pool benchmark comparison (C++17 adapter) from: ${THREADFORGE_REFERENCE_REPO}")
    add_library(reference_pool_adapter STATIC reference_pool_adapter.cpp)
    set_target_properties(reference_pool_adapter PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    target_include_directories(reference_pool_adapter
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
        SYSTEM PRIVATE "${THREADFORGE_REFERENCE_REPO}/src"
    )
    find_package(Threads REQUIRED)
    target_link_libraries(reference_pool_adapter PUBLIC Threads::Threads)

    foreach(tgt threadforge_gbench threadforge_bench_report)
        target_compile_definitions(${tgt} PRIVATE THREADFORGE_HAS_REFERENCE_POOL=1)
        target_link_libraries(${tgt} PRIVATE reference_pool_adapter)
    endforeach()
else()
    message(STATUS "Reference Cpp-Thread-Pool repo not specified; skipping reference target in benchmarks.")
endif()
