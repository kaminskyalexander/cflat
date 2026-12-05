find_package(benchmark CONFIG REQUIRED)

add_executable(cflat_benchmarks lexer/lexer_benchmarks.cpp)
set_target_properties(cflat_benchmarks PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)
target_compile_definitions(cflat_benchmarks PRIVATE
    CFLAT_LEXER_INPUTS="${PROJECT_SOURCE_DIR}/test/lexer/inputs"
)
target_link_libraries(cflat_benchmarks PRIVATE
    cflat_lexer
    benchmark::benchmark_main
)
