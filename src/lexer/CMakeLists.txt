set(token_kinds "${CMAKE_CURRENT_BINARY_DIR}/token_kinds.generated.inc")
cflat_tablegen("${token_kinds}" -gen-token-kinds "${cflat_grammar}")

add_library(cflat_lexer STATIC lexer.cpp "${token_kinds}")
target_include_directories(cflat_lexer PUBLIC
    "${PROJECT_SOURCE_DIR}/src" "${CMAKE_CURRENT_BINARY_DIR}"
)
target_link_libraries(cflat_lexer PUBLIC cflat_llvm LLVMSupport)
