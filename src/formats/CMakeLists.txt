find_package(ZLIB REQUIRED)
add_library(ijh_formats STATIC area.cpp font.cpp game_files.cpp gob.cpp level.cpp picture.cpp png.cpp resources.cpp save.cpp script.cpp sprite.cpp tokens.cpp)
target_link_libraries(ijh_formats PUBLIC ijh_core PRIVATE ZLIB::ZLIB)
