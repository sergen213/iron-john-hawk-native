add_library(ijh_scene STATIC capture.cpp replay.cpp)
target_link_libraries(ijh_scene PUBLIC ijh_port ijh_runtime ijh_win32 ijh_core)
