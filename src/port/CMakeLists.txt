# The game itself. ijh-reference has a build of its own, with the comparison in it (IJH_REFERENCE).
set(IJH_PORT_SOURCES
    areas.cpp blit.cpp camera.cpp collision.cpp drawing.cpp levels.cpp levels_folders.cpp levels_geometry.cpp levels_platform.cpp
    levels_play.cpp levels_reader.cpp levels_saves.cpp levels_scripts.cpp levels_state.cpp levels_words.cpp levels_world.cpp light.cpp
    media.cpp media_calls.cpp media_film.cpp media_keyboard.cpp media_music.cpp media_sound.cpp media_start.cpp media_stores.cpp
    objects_draw.cpp physics.cpp resources.cpp resources_animations.cpp resources_archive.cpp resources_disc.cpp resources_files.cpp
    resources_level.cpp resources_memory.cpp resources_open.cpp resources_pictures.cpp resources_types.cpp screens.cpp screens_canvas.cpp
    screens_dialogs.cpp screens_drawing.cpp screens_files.cpp screens_loading.cpp screens_pointer.cpp screens_start.cpp script.cpp
    script_flow.cpp script_media.cpp script_objects.cpp script_places.cpp script_step.cpp script_values.cpp search.cpp spans.cpp)
add_library(ijh_port STATIC ${IJH_PORT_SOURCES} messages.cpp start_data.cpp)
target_link_libraries(ijh_port PUBLIC ijh_core PRIVATE ijh_formats ijh_host)
if(IJH_BUILD_REFERENCE)
    add_library(ijh_port_compared STATIC ${IJH_PORT_SOURCES}
        levels_trial.cpp media_trial.cpp port.cpp resources_journal.cpp resources_trial.cpp screens_trial.cpp screens_watch.cpp
        script_rehearsal.cpp script_trial.cpp)
    target_compile_definitions(ijh_port_compared PUBLIC IJH_REFERENCE)
    target_link_libraries(ijh_port_compared PUBLIC ijh_core PRIVATE ijh_formats ijh_host)
endif()
