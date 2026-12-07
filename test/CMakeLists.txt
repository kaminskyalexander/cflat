find_program(LIT_EXECUTABLE NAMES llvm-lit lit
    HINTS "${LLVM_TOOLS_BINARY_DIR}" REQUIRED)
find_program(FILECHECK_EXECUTABLE NAMES FileCheck
    HINTS "${LLVM_TOOLS_BINARY_DIR}" REQUIRED)
set(lit_dir "${CMAKE_CURRENT_BINARY_DIR}")
if(CMAKE_CONFIGURATION_TYPES)
    string(APPEND lit_dir "/$<CONFIG>")
endif()

# Resolve target paths after CMake selects the build configuration.
configure_file(lit.site.cfg.py.in lit.site.cfg.py.gen @ONLY)
file(GENERATE OUTPUT "${lit_dir}/lit.site.cfg.py"
    INPUT "${CMAKE_CURRENT_BINARY_DIR}/lit.site.cfg.py.gen")

foreach(suite IN ITEMS lexer parser sema ir)
    add_test(NAME lit.${suite}
        COMMAND "${LIT_EXECUTABLE}" -sv --skip-test-time-recording
                "${lit_dir}/${suite}"
    )
    set_tests_properties(lit.${suite} PROPERTIES LABELS "regression;${suite}")
endforeach()
