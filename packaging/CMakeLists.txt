# Install rules for both executables and the desktop files:
#   cmake --install build/linux-release --prefix ~/.local
include(GNUInstallDirs)
foreach(program ijh-native ijh-launcher)
    if(TARGET ${program})
        install(TARGETS ${program} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endforeach()
install(FILES ijh-native.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES io.github.sergen213.IronJohnHawkNative.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES icon/ijh-native.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES ${PROJECT_SOURCE_DIR}/LICENSE licences/THIRD_PARTY_NOTICES.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/ijh-native)

if(IJH_BUILD_TESTS)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        foreach(name content_gate collect_sources repository_check scripts)
            add_test(NAME packaging_${name} COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_${name}.py)
        endforeach()
    endif()
endif()
