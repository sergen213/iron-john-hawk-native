add_library(ijh_enhance STATIC cache.cpp enlarge.cpp generate.cpp kernels_avx2.cpp kernels_base.cpp service.cpp sources.cpp xbrz.cpp)
target_link_libraries(ijh_enhance PUBLIC ijh_core ijh_formats)
# The loops only turn into vector code with these, and -ffp-contract=off keeps both variants equal bit by bit.
set(kernel_options $<$<NOT:$<CONFIG:Debug>>:-O3> -fno-math-errno -fno-trapping-math -ffp-contract=off)
set_source_files_properties(cache.cpp enlarge.cpp kernels_base.cpp xbrz.cpp PROPERTIES COMPILE_OPTIONS "${kernel_options}")
set_source_files_properties(kernels_avx2.cpp PROPERTIES COMPILE_OPTIONS "${kernel_options};-mavx2")
