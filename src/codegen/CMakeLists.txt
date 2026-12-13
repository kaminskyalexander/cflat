add_library(cflat_codegen STATIC functions.cpp)
target_link_libraries(cflat_codegen PUBLIC cflat_sema LLVMCore)

add_subdirectory(ir)
add_subdirectory(mir)
