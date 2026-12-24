add_executable(test_video movie_test.cpp)
target_link_libraries(test_video PRIVATE ijh_video GTest::gtest_main)
gtest_discover_tests(test_video TEST_PREFIX video.)
