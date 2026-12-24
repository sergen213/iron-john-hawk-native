find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg Concurrent LinguistTools)
set(CMAKE_AUTOMOC ON)

add_library(ijh_launcher STATIC
    startup.cpp settings_store.cpp context.cpp diagnostics.cpp game_runner.cpp
    theme.cpp widgets.cpp texts.cpp media_picker.cpp import_wizard.cpp main_window.cpp
    play_page.cpp installation_page.cpp settings_pages.cpp saves_page.cpp multiplayer_page.cpp diagnostics_page.cpp
    # listed for moc
    context.h settings_store.h game_runner.h import_wizard.h main_window.h)
target_link_libraries(ijh_launcher PUBLIC ijh_core ijh_saves Qt6::Widgets Qt6::Svg Qt6::Concurrent SDL3::SDL3)

file(GLOB launcher_art CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/art/*.svg)
qt_add_resources(ijh_launcher launcher_art PREFIX /art BASE ${CMAKE_CURRENT_SOURCE_DIR}/art FILES ${launcher_art})
qt_add_resources(ijh_launcher launcher_icon PREFIX /icon BASE ${CMAKE_CURRENT_SOURCE_DIR}/../../packaging/icon FILES ${CMAKE_CURRENT_SOURCE_DIR}/../../packaging/icon/ijh-native.svg)
# After changing visible text: cmake --build <dir> --target update_translations
qt_add_translations(ijh_launcher
    TS_FILES i18n/ijh-launcher_de.ts i18n/ijh-launcher_tr.ts
    PLURALS_TS_FILE i18n/ijh-launcher_en.ts
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -locations none -no-obsolete)

add_executable(ijh-launcher main.cpp)
target_link_libraries(ijh-launcher PRIVATE ijh_launcher ijh_installer)
install(TARGETS ijh-launcher RUNTIME DESTINATION bin)
