add_executable(ijh_scene_tests replay_test.cpp)
target_link_libraries(ijh_scene_tests PRIVATE ijh_own ijh_scene GTest::gtest_main)
ijh_discover_tests(ijh_scene_tests scene)
