cmake_minimum_required(VERSION 3.16)

project(rx_compiler LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_program(RX_FLOCK flock)
if(RX_FLOCK)
  set(CMAKE_CXX_COMPILER_LAUNCHER
      "${RX_FLOCK}"
      "${CMAKE_BINARY_DIR}/.rx-cc.lock")
endif()

set(ANTLR_GENERATED_DIR
    ${CMAKE_SOURCE_DIR}/generated/antlr
)
set(RX_INCLUDE_DIR 
    ${CMAKE_SOURCE_DIR}/include)

add_executable(rx-compiler
    src/main.cpp
    src/ast.cpp

    src/ir/ir_module.cpp
    src/ir/ir_builder.cpp
    src/ir/ir_type.cpp
    src/ir/llvm_printer.cpp
    src/ir/ir_generator.cpp
    src/ir/irgen_context.cpp
    src/ir/function_irgen.cpp
    src/ir/statement_irgen.cpp
    src/ir/expression_irgen.cpp
    src/ir/control_flow_irgen.cpp
    src/ir/type_lowering.cpp
    src/ir/data_layout.cpp
    src/ir/heap_irgen.cpp
    src/ir/runtime.cpp
    src/semantic/context.cpp
    src/semantic/scope.cpp
    src/semantic/semantic_checker.cpp
    src/semantic/type.cpp

    ${ANTLR_GENERATED_DIR}/RxLexer.cpp
    ${ANTLR_GENERATED_DIR}/RxParser.cpp
    ${ANTLR_GENERATED_DIR}/RxParserVisitor.cpp
    ${ANTLR_GENERATED_DIR}/RxParserBaseVisitor.cpp
)

target_include_directories(rx-compiler PRIVATE
    ${RX_INCLUDE_DIR} 
    ${ANTLR_GENERATED_DIR}
    /usr/local/include/antlr4-runtime
)

target_link_directories(rx-compiler PRIVATE
    /usr/local/lib
)

target_link_libraries(rx-compiler PRIVATE
    antlr4-runtime
)