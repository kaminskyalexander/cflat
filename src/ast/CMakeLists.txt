add_library(cflat_ast STATIC ast.cpp)
target_include_directories(cflat_ast PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(cflat_ast PUBLIC cflat_llvm LLVMSupport)
