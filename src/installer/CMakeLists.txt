find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(LibArchive REQUIRED)
find_package(ZLIB REQUIRED)
find_package(nlohmann_json 3.9 REQUIRED)

add_library(ijh_installer STATIC archive.cpp cli.cpp detect.cpp image.cpp import.cpp installation.cpp known.cpp manifest.cpp media.cpp rar.cpp rar_ppm.cpp util.cpp)
target_link_libraries(ijh_installer PUBLIC ijh_core PRIVATE OpenSSL::Crypto LibArchive::LibArchive ZLIB::ZLIB nlohmann_json::nlohmann_json)
