add_executable(ijh_audio_tests mixer_test.cpp)
target_link_libraries(ijh_audio_tests PRIVATE ijh_audio GTest::gtest_main)
ijh_discover_tests(ijh_audio_tests audio ENVIRONMENT SDL_AUDIODRIVER=dummy)
