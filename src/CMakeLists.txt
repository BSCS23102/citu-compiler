cmake_minimum_required(VERSION 3.20)

project(citu_compiler LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(citu_compiler_core
    src/lexer.cpp
    src/parser.cpp
    src/semantic_analyzer.cpp
    src/code_generator.cpp
    src/intermediate_code.cpp
    src/optimizer1.cpp
    src/optimizer2.cpp
    src/ir_ast_lowerer.cpp
)
target_include_directories(citu_compiler_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

add_executable(citu-compiler src/main.cpp)
target_link_libraries(citu-compiler PRIVATE citu_compiler_core)

add_executable(compiler_tests tests/compiler_tests.cpp)
target_link_libraries(compiler_tests PRIVATE citu_compiler_core)

if(MSVC)
    target_compile_options(citu_compiler_core PRIVATE /W4)
    target_compile_options(citu-compiler PRIVATE /W4)
    target_compile_options(compiler_tests PRIVATE /W4)
else()
    target_compile_options(citu_compiler_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(citu-compiler PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(compiler_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_test(NAME compiler_smoke_tests COMMAND compiler_tests)
set_tests_properties(compiler_smoke_tests PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_test(
    NAME compiler_cli_generates_assembly
    COMMAND citu-compiler
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/01_arithmetic.citu"
        -o "${CMAKE_CURRENT_BINARY_DIR}/cli-output.asm"
        --dump-ir "${CMAKE_CURRENT_BINARY_DIR}/cli-example"
)

add_test(
    NAME compiler_cli_rejects_semantic_error
    COMMAND citu-compiler
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/invalid_undeclared.citu"
        -o "${CMAKE_CURRENT_BINARY_DIR}/invalid-output.asm"
)
set_tests_properties(compiler_cli_rejects_semantic_error PROPERTIES
    WILL_FAIL TRUE
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/01_arithmetic.citu"
    "${CMAKE_CURRENT_BINARY_DIR}/cli-default-input.citu"
    COPYONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/01_arithmetic.citu"
    "${CMAKE_CURRENT_BINARY_DIR}/cli-collision-input.citu"
    COPYONLY
)

add_test(
    NAME compiler_cli_uses_default_output_path
    COMMAND citu-compiler
        "${CMAKE_CURRENT_BINARY_DIR}/cli-default-input.citu"
)

add_test(
    NAME compiler_cli_prevents_overwriting_input
    COMMAND citu-compiler
        "${CMAKE_CURRENT_BINARY_DIR}/cli-collision-input.citu"
        -o "${CMAKE_CURRENT_BINARY_DIR}/cli-collision-input.citu"
)
set_tests_properties(compiler_cli_prevents_overwriting_input PROPERTIES
    WILL_FAIL TRUE
)
