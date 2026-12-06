set(parser_tables "${CMAKE_CURRENT_BINARY_DIR}/parser_tables.generated.inc")
cflat_tablegen("${parser_tables}" -gen-parser-tables "${cflat_grammar}")

add_library(cflat_parser_tables INTERFACE "${parser_tables}")
target_compile_features(cflat_parser_tables INTERFACE cxx_std_23)
target_include_directories(cflat_parser_tables INTERFACE
    "${PROJECT_SOURCE_DIR}/src" "${CMAKE_CURRENT_BINARY_DIR}"
)

add_library(cflat_parser STATIC parser.cpp ast_builder.cpp)
target_link_libraries(cflat_parser
    PUBLIC cflat_ast cflat_lexer
    PRIVATE cflat_parser_tables
)
