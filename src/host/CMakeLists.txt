add_library(ijh_host STATIC clock.cpp files.cpp film.cpp input.cpp music.cpp picture.cpp settings.cpp sound.cpp text.cpp)
target_link_libraries(ijh_host PUBLIC ijh_audio ijh_core PRIVATE ijh_video)
