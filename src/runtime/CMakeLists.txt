add_library(ijh_runtime STATIC switch.S seh32.S seh.cpp thread.cpp memory.cpp loader.cpp hook.cpp sync.cpp)
target_link_libraries(ijh_runtime PUBLIC ijh_core)
# Guest transitions switch stacks, which a CET shadow stack would reject.
target_compile_options(ijh_runtime PRIVATE -fcf-protection=none)
