add_executable(ijh_core_tests core_test.cpp)
target_include_directories(ijh_core_tests PRIVATE ${CMAKE_SOURCE_DIR}/tests)
target_link_libraries(ijh_core_tests PRIVATE ijh_core GTest::gtest_main)
ijh_discover_tests(ijh_core_tests core)
