add_executable(ijh_enhance_tests cache_test.cpp enlarge_test.cpp generate_test.cpp service_test.cpp)
target_link_libraries(ijh_enhance_tests PRIVATE ijh_enhance GTest::gtest_main)
ijh_discover_tests(ijh_enhance_tests enhance)
