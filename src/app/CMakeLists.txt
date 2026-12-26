find_package(nlohmann_json REQUIRED)
add_library(ijh_app STATIC display.cpp backdrop.cpp scene_view.cpp overlay.cpp options.cpp diagnostics.cpp session.cpp script.cpp frame_store.cpp)
target_link_libraries(ijh_app PUBLIC ijh_input_game ijh_host ijh_game ijh_scene ijh_enhance ijh_renderer ijh_audio ijh_formats ijh_installer ijh_core SDL3::SDL3 nlohmann_json::nlohmann_json)
# The part that ijh-native and ijh-reference (src/reference) have each of its own: how the game's functions are called and who answers for the machine.
add_library(ijh_own OBJECT program_own.cpp ../port/platform_host.cpp ../runtime/direct.cpp ../runtime/memory.cpp)
target_link_libraries(ijh_own PUBLIC ijh_port ijh_host ijh_core)
add_executable(ijh-native main.cpp)
target_link_libraries(ijh-native PRIVATE ijh_own ijh_app)
install(TARGETS ijh-native RUNTIME)
