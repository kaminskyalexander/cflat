find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(cflat_tblgen_tests tblgen/tblgen_test.cpp)
target_link_libraries(cflat_tblgen_tests PRIVATE cflat_tblgen GTest::gtest_main)
target_compile_definitions(cflat_tblgen_tests PRIVATE
    CFLAT_GRAMMAR="${cflat_grammar}"
    CFLAT_TBLGEN_INPUTS="${CMAKE_CURRENT_SOURCE_DIR}/tblgen/inputs"
)
gtest_discover_tests(cflat_tblgen_tests PROPERTIES LABELS tblgen)
