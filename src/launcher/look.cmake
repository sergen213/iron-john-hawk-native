# Colours, style sheet and icons, shared by the launcher and the inspector (which is also built without the launcher).
if(TARGET ijh_look)
    return()
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg)
add_library(ijh_look STATIC ${CMAKE_CURRENT_LIST_DIR}/theme.cpp)
target_link_libraries(ijh_look PUBLIC Qt6::Widgets Qt6::Svg)
file(GLOB look_art CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/art/*.svg)
qt_add_resources(ijh_look look_art PREFIX /art BASE ${CMAKE_CURRENT_LIST_DIR}/art FILES ${look_art})
