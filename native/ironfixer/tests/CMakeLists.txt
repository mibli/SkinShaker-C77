add_executable(IronFixerTests PipelineTests.cpp ExecutionQueueTests.cpp NativeExecutionBoundaryTests.cpp
    NativeFlightRegistryTests.cpp)
target_link_libraries(IronFixerTests PRIVATE IronFixer GTest::gtest_main)
skinshaker_enable_warnings(IronFixerTests)

include(GoogleTest)
gtest_discover_tests(IronFixerTests)
