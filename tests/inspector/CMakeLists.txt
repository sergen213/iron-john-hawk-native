if(NOT TARGET ijh_inspector) # IJH_BUILD_INSPECTOR=OFF
    return()
endif()
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(test_inspector library_test.cpp window_test.cpp game_test.cpp)
add_executable(inspector_capture capture.cpp) # pictures of all pages, see the head of the file
foreach(program test_inspector inspector_capture)
    target_include_directories(${program} PRIVATE ${CMAKE_SOURCE_DIR}/tests)
    target_link_libraries(${program} PRIVATE ijh_inspector Qt6::Test GTest::gtest)
endforeach()
set(inspector_environment "QT_QPA_PLATFORM=offscreen;SDL_AUDIODRIVER=dummy;LC_ALL=C.UTF-8;QT_ACCESSIBILITY=0")
gtest_discover_tests(test_inspector TEST_FILTER "-RealGame.*" DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120
    PROPERTIES ENVIRONMENT "${inspector_environment}" TIMEOUT 120 LABELS unit)
gtest_discover_tests(test_inspector TEST_LIST test_inspector_game TEST_FILTER "RealGame.*" DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120
    PROPERTIES ENVIRONMENT "${inspector_environment}" TIMEOUT 900 LABELS game)
