add_library(ijh_game STATIC config_file.cpp messages.cpp saves.cpp timing.cpp view.cpp)
target_link_libraries(ijh_game PUBLIC ijh_host ijh_core PRIVATE ijh_formats)
