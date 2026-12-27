# Windows never reach the desktop: every run goes through scripts/headless.sh. Exit code 77 = no GPU or no session.
get_filename_component(headless ../../scripts/headless.sh ABSOLUTE)

add_executable(ijh_renderer_tests canvas_test.cpp)
target_link_libraries(ijh_renderer_tests PRIVATE ijh_renderer GTest::gtest)
target_link_options(ijh_renderer_tests PRIVATE -Wl,--wrap=SDL_GL_SwapWindow) # a test looks at the buffer before it is shown
target_compile_definitions(ijh_renderer_tests PRIVATE IJH_HEADLESS_SCRIPT="${headless}")
target_compile_options(ijh_renderer_tests PRIVATE -Wno-missing-field-initializers)
foreach(mode Vulkan VulkanRenderPasses OpenGL OpenGLNoPersistent)
    add_test(NAME renderer.${mode} COMMAND ${headless} $<TARGET_FILE:ijh_renderer_tests> --gtest_filter=*/${mode})
endforeach()
add_test(NAME renderer.Vulkan_x11 COMMAND ${headless} --x11 $<TARGET_FILE:ijh_renderer_tests> --gtest_filter=*/Vulkan)
add_test(NAME renderer.OpenGL_x11 COMMAND ${headless} --x11 $<TARGET_FILE:ijh_renderer_tests> --gtest_filter=*/OpenGL)
add_test(NAME renderer.Vulkan_fractional COMMAND ${headless} --scale 1.5 $<TARGET_FILE:ijh_renderer_tests> --gtest_filter=*/Vulkan)
add_test(NAME renderer.OpenGL_fractional COMMAND ${headless} --scale 1.5 $<TARGET_FILE:ijh_renderer_tests> --gtest_filter=*/OpenGL)
add_test(NAME renderer.general COMMAND ${headless} $<TARGET_FILE:ijh_renderer_tests> --gtest_filter=PresentRect.*:Fallback.*)
get_property(tests DIRECTORY PROPERTY TESTS)
set_tests_properties(${tests} PROPERTIES LABELS gpu SKIP_RETURN_CODE 77 TIMEOUT 900 RESOURCE_LOCK gpu)

add_executable(ijh_renderer_bench bench.cpp)
target_link_libraries(ijh_renderer_bench PRIVATE ijh_renderer)
target_compile_options(ijh_renderer_bench PRIVATE -Wno-missing-field-initializers)
