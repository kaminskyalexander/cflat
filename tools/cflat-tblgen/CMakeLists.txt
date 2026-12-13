add_library(cflat_tblgen STATIC grammar.cpp lr0.cpp slr1.cpp)
target_include_directories(cflat_tblgen PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(cflat_tblgen PUBLIC cflat_llvm LLVMTableGen)

add_executable(cflat-tblgen
    main.cpp
    emit_parser_tables.cpp
    emit_token_kinds.cpp
    emit_x86.cpp
)
set_target_properties(cflat-tblgen PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)
target_link_libraries(cflat-tblgen PRIVATE cflat_tblgen)
