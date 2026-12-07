add_library(cflat_ir STATIC emit.cpp)
target_link_libraries(cflat_ir PUBLIC cflat_sema LLVMCore)
