add_executable(ijh_win32_tests ddraw_test.cpp dinput_test.cpp miles_test.cpp files_test.cpp kernel_test.cpp)
target_include_directories(ijh_win32_tests PRIVATE ${CMAKE_SOURCE_DIR}/tests)
target_link_libraries(ijh_win32_tests PRIVATE ijh_win32 GTest::gtest_main)
ijh_discover_tests(ijh_win32_tests win32 ENVIRONMENT SDL_AUDIODRIVER=dummy)
