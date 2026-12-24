find_package(GTest REQUIRED)
include(GoogleTest)
# Labels, for ctest -L and -LE:
#   unit  synthetic data only
#   game  needs the user's own copy of the game: IJH_GAME_DIR names its folder when ctest runs
#   gpu   needs a graphics device; runs in a private session (scripts/headless.sh)
# A test without what it needs reports SKIPPED: GTEST_SKIP(), or exit status 77.

# ijh_discover_tests(target prefix [GAME filter] [TIMEOUT seconds] [ENVIRONMENT var=value...])
# GAME: the GoogleTest filter of the tests that need the game; all others get the label unit.
function(ijh_discover_tests target prefix)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "GAME;TIMEOUT" "ENVIRONMENT")
    if(NOT arg_TIMEOUT)
        set(arg_TIMEOUT 300) # for a machine that is busy with something else
    endif()
    set(common TEST_PREFIX ${prefix}. DISCOVERY_TIMEOUT 120)
    set(properties TIMEOUT ${arg_TIMEOUT})
    if(arg_ENVIRONMENT)
        list(APPEND properties ENVIRONMENT "${arg_ENVIRONMENT}")
    endif()
    if(arg_GAME)
        gtest_discover_tests(${target} ${common} TEST_LIST ${target}_game TEST_FILTER "${arg_GAME}" PROPERTIES LABELS game ${properties})
        gtest_discover_tests(${target} ${common} TEST_FILTER "-${arg_GAME}" PROPERTIES LABELS unit ${properties})
    else()
        gtest_discover_tests(${target} ${common} PROPERTIES LABELS unit ${properties})
    endif()
endfunction()

# Every tests/<name>/CMakeLists.txt is picked up.
file(GLOB test_folders CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*/CMakeLists.txt)
foreach(file IN LISTS test_folders)
    get_filename_component(folder ${file} DIRECTORY)
    add_subdirectory(${folder})
endforeach()
