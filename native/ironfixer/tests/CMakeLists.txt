find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
    include(FetchContent)
    set(INSTALL_GTEST OFF CACHE BOOL "Do not install GoogleTest" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "Do not build GoogleMock" FORCE)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG b514bdc898e2951020cbdca1304b75f5950d1f59 # v1.15.2
        SYSTEM
    )
    FetchContent_MakeAvailable(googletest)
endif()

add_executable(IronFixerTests PipelineTests.cpp ExecutionQueueTests.cpp)
target_link_libraries(IronFixerTests PRIVATE IronFixer GTest::gtest_main)
skinshaker_enable_warnings(IronFixerTests)

include(GoogleTest)
gtest_discover_tests(IronFixerTests)
