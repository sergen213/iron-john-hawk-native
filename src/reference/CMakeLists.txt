if(NOT IJH_BUILD_REFERENCE)
    return()
endif()
add_library(ijh_reference OBJECT program.cpp widen.cpp ../runtime/memory.cpp
    port/library_files.cpp port/media_platform.cpp port/screens_platform.cpp port/system_platform.cpp
    runtime/switch.S runtime/seh32.S runtime/seh.cpp runtime/thread.cpp runtime/loader.cpp runtime/hook.cpp runtime/sync.cpp
    win32/kernel32.cpp win32/files.cpp win32/locale.cpp win32/user32.cpp win32/pixels.cpp win32/misc.cpp win32/ddraw.cpp win32/dinput.cpp win32/miles.cpp win32/smack.cpp)
target_link_libraries(ijh_reference PUBLIC ijh_port_compared ijh_game ijh_host ijh_installer ijh_core)
# Guest transitions switch stacks, which a CET shadow stack would reject.
target_compile_options(ijh_reference PRIVATE -fcf-protection=none)
add_executable(ijh-reference ../app/main.cpp)
target_link_libraries(ijh-reference PRIVATE ijh_reference ijh_app)
