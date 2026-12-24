# The list of actions is also used by the launcher, which has no game; ijh_input_game adds what looks into the running one.
add_library(ijh_input STATIC actions.cpp controls.cpp keys.cpp feeder.cpp router.cpp)
target_link_libraries(ijh_input PUBLIC ijh_core SDL3::SDL3)
add_library(ijh_input_game STATIC game_view.cpp input.cpp virtual_pad.cpp)
target_link_libraries(ijh_input_game PUBLIC ijh_input ijh_win32 ijh_runtime)
