add_executable(ijh_core_tests core_test.cpp)
target_link_libraries(ijh_core_tests PRIVATE ijh_core GTest::gtest_main)
gtest_discover_tests(ijh_core_tests TEST_PREFIX core.)
