add_library(cflat_sema STATIC sema.cpp)
target_link_libraries(cflat_sema PUBLIC cflat_ast)
