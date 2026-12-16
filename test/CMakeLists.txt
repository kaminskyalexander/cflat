find_program(LIT_EXECUTABLE NAMES llvm-lit lit
    HINTS "${LLVM_TOOLS_BINARY_DIR}" REQUIRED)
find_program(FILECHECK_EXECUTABLE NAMES FileCheck
    HINTS "${LLVM_TOOLS_BINARY_DIR}" REQUIRED)
find_program(LLC_EXECUTABLE NAMES llc-23 llc
    HINTS "${LLVM_TOOLS_BINARY_DIR}" REQUIRED)

# Native execution uses the x86-64 Linux startup object and dynamic loader.
set(integration_enabled False)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux"
        AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64"
        AND NOT CMAKE_CROSSCOMPILING)
    find_file(CRT1_OBJECT crt1.o
        HINTS ${CMAKE_C_IMPLICIT_LINK_DIRECTORIES} REQUIRED)
    find_file(DYNAMIC_LOADER ld-linux-x86-64.so.2
        HINTS ${CMAKE_C_IMPLICIT_LINK_DIRECTORIES} REQUIRED)
    set(integration_enabled True)
endif()

set(lit_dir "${CMAKE_CURRENT_BINARY_DIR}")
if(CMAKE_CONFIGURATION_TYPES)
    string(APPEND lit_dir "/$<CONFIG>")
endif()

# Resolve target paths after CMake selects the build configuration.
configure_file(lit.site.cfg.py.in lit.site.cfg.py.gen @ONLY)
file(GENERATE OUTPUT "${lit_dir}/lit.site.cfg.py"
    INPUT "${CMAKE_CURRENT_BINARY_DIR}/lit.site.cfg.py.gen")

foreach(suite IN ITEMS lexer parser sema ir mir)
    add_test(NAME lit.${suite}
        COMMAND "${LIT_EXECUTABLE}" -sv --skip-test-time-recording
                "${lit_dir}/${suite}"
    )
    set_tests_properties(lit.${suite} PROPERTIES LABELS "regression;${suite}")
endforeach()

if(integration_enabled)
    foreach(backend IN ITEMS ir mir mir_opt)
        add_test(NAME lit.integration.${backend}
            COMMAND "${LIT_EXECUTABLE}" -sv --skip-test-time-recording
                    --param backend=${backend} "${lit_dir}/integration"
        )
        # All configurations share lit's temporary output paths.
        set_tests_properties(lit.integration.${backend} PROPERTIES
            LABELS "regression;integration;${backend}"
            RESOURCE_LOCK integration_outputs
        )
    endforeach()
endif()
