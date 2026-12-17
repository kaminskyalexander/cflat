if(NOT TARGET LLVMX86CodeGen)
    message(FATAL_ERROR "cflat requires LLVM with the X86 backend enabled")
endif()

set(x86_include "${CMAKE_CURRENT_BINARY_DIR}/x86.generated.inc")
cflat_tablegen("${x86_include}" -gen-x86 "${PROJECT_SOURCE_DIR}/data/x86.td")

add_library(cflat_mir STATIC
    "${x86_include}"
    emit.cpp
    opt/branch_folding.cpp
    opt/constant_folding.cpp
    opt/promote_stack_slots.cpp
    opt/strength_reduction.cpp
    optimize.cpp
    x86.cpp
)
target_include_directories(cflat_mir PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(cflat_mir PUBLIC cflat_codegen PRIVATE LLVMX86CodeGen)
