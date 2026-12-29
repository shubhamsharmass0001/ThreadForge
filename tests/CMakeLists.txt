include(FetchContent)

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

include(GoogleTest)

add_executable(threadforge_tests
    test_core_scheduling.cpp
    test_advanced_features.cpp
    test_resizing_and_limits.cpp
    test_work_stealing.cpp
    test_stress_and_metrics.cpp
)

target_link_libraries(threadforge_tests
    PRIVATE
        threadforge
        GTest::gtest_main
)

gtest_discover_tests(threadforge_tests)
