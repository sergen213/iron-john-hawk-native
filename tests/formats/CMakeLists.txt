add_executable(ijh_formats_tests archive_test.cpp picture_test.cpp level_test.cpp script_test.cpp save_test.cpp damage_test.cpp game_test.cpp)
target_link_libraries(ijh_formats_tests PRIVATE ijh_formats GTest::gtest_main)
gtest_discover_tests(ijh_formats_tests TEST_PREFIX formats.)
