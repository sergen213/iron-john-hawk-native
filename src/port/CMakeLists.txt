add_library(ijh_port STATIC port.cpp camera.cpp collision.cpp light.cpp physics.cpp)
target_link_libraries(ijh_port PUBLIC ijh_runtime PRIVATE ijh_core)
