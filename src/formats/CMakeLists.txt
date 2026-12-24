find_package(ZLIB REQUIRED)
add_library(ijh_formats STATIC png.cpp)
target_link_libraries(ijh_formats PUBLIC ijh_core PRIVATE ZLIB::ZLIB)
