find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(cflat_lexer_tests lexer/lexer_test.cpp)
target_link_libraries(cflat_lexer_tests PRIVATE cflat_lexer GTest::gtest_main)
gtest_discover_tests(cflat_lexer_tests PROPERTIES LABELS lexer)

add_executable(cflat_tblgen_tests tblgen/tblgen_test.cpp)
target_link_libraries(cflat_tblgen_tests PRIVATE cflat_tblgen GTest::gtest_main)
target_compile_definitions(cflat_tblgen_tests PRIVATE
    CFLAT_GRAMMAR="${cflat_grammar}"
    CFLAT_TBLGEN_INPUTS="${CMAKE_CURRENT_SOURCE_DIR}/tblgen/inputs"
)
gtest_discover_tests(cflat_tblgen_tests PROPERTIES LABELS tblgen)

add_executable(cflat_parser_tables_tests parser/parser_tables_test.cpp)
target_link_libraries(cflat_parser_tables_tests PRIVATE
    cflat_parser_tables GTest::gtest_main
)
gtest_discover_tests(cflat_parser_tables_tests PROPERTIES LABELS tblgen)

add_executable(cflat_parser_tests parser/ast_test.cpp)
target_link_libraries(cflat_parser_tests PRIVATE cflat_parser GTest::gtest_main)
gtest_discover_tests(cflat_parser_tests PROPERTIES LABELS parser)

add_executable(cflat_sema_tests sema/sema_test.cpp)
target_link_libraries(cflat_sema_tests PRIVATE
    cflat_parser cflat_sema GTest::gtest_main
)
gtest_discover_tests(cflat_sema_tests PROPERTIES LABELS sema)
