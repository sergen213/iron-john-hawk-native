add_library(ijh_audio STATIC mixer.cpp)
target_link_libraries(ijh_audio PUBLIC ijh_core SDL3::SDL3)
