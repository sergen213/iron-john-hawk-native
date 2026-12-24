foreach(needed ijh_core ijh_formats ijh_enhance ijh_audio ijh_video)
    if(NOT TARGET ${needed}) # left out with IJH_SKIP_MODULES
        message(STATUS "ijh-inspector is not built: it needs ${needed}")
        return()
    endif()
endforeach()
include(${CMAKE_SOURCE_DIR}/src/launcher/look.cmake)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg Concurrent)
set(CMAKE_AUTOMOC ON)

add_library(ijh_inspector STATIC
    library.cpp scene.cpp session.cpp widgets.cpp describe.cpp hex_view.cpp level_view.cpp player.cpp film.cpp export_dialog.cpp main_window.cpp
    browser_page.cpp picture_page.cpp animation_page.cpp sound_page.cpp film_page.cpp script_page.cpp level_page.cpp enhancement_page.cpp save_page.cpp report_page.cpp
    # listed for moc
    session.h widgets.h hex_view.h level_view.h main_window.h)
target_link_libraries(ijh_inspector PUBLIC ijh_look ijh_core ijh_formats ijh_enhance ijh_audio ijh_video Qt6::Widgets Qt6::Concurrent SDL3::SDL3)
file(GLOB inspector_art CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/art/*.svg)
qt_add_resources(ijh_inspector inspector_art PREFIX /art BASE ${CMAKE_CURRENT_SOURCE_DIR}/art FILES ${inspector_art})
qt_add_resources(ijh_inspector inspector_icon PREFIX /icon BASE ${CMAKE_SOURCE_DIR}/packaging/icon FILES ${CMAKE_SOURCE_DIR}/packaging/icon/ijh-inspector.svg)

add_executable(ijh-inspector main.cpp)
target_link_libraries(ijh-inspector PRIVATE ijh_inspector)
install(TARGETS ijh-inspector RUNTIME DESTINATION bin)
