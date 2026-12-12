add_library(cflat_runtime STATIC runtime.c)
target_compile_features(cflat_runtime PRIVATE c_std_11)
