add_executable(ijh-resources main.cpp render.cpp)
target_link_libraries(ijh-resources PRIVATE ijh_formats)
install(TARGETS ijh-resources RUNTIME)
