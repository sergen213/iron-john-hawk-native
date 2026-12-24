add_library(ijh_win32 STATIC kernel32.cpp files.cpp locale.cpp user32.cpp pixels.cpp misc.cpp ddraw.cpp dinput.cpp miles.cpp smack.cpp)
target_link_libraries(ijh_win32 PUBLIC ijh_runtime ijh_audio ijh_core PRIVATE ijh_video)
