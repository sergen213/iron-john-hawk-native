add_library(ijh_core STATIC log.cpp paths.cpp config.cpp atomic_file.cpp)
target_link_libraries(ijh_core PUBLIC Threads::Threads)
