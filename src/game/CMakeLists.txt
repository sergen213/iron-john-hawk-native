add_library(ijh_game STATIC config_file.cpp messages.cpp timing.cpp view.cpp)
target_link_libraries(ijh_game PUBLIC ijh_win32 ijh_runtime ijh_core)
