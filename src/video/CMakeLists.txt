find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
add_library(ijh_video STATIC smacker.cpp)
target_link_libraries(ijh_video PUBLIC ijh_core PRIVATE PkgConfig::FFMPEG)
