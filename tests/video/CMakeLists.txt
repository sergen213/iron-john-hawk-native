add_executable(test_video movie_test.cpp)
target_include_directories(test_video PRIVATE ${CMAKE_SOURCE_DIR}/tests)
target_link_libraries(test_video PRIVATE ijh_video GTest::gtest_main)
ijh_discover_tests(test_video video GAME "OriginalFilms.*" TIMEOUT 900)
