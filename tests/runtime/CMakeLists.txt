add_executable(test_runtime test_runtime.cpp calls_test.cpp sync_test.cpp loader_test.cpp seh_test.cpp seh_guest.S)
target_include_directories(test_runtime PRIVATE ${CMAKE_SOURCE_DIR}/tests)
target_link_libraries(test_runtime PRIVATE ijh_runtime GTest::gtest_main)
ijh_discover_tests(test_runtime runtime)
