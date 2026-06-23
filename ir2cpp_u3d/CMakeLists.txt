cmake_minimum_required(VERSION 3.16)
project(ir2cpp_compiler LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Source files
set(COMPILER_SOURCES
    src/IlParser.cpp
    src/IlToIrConverter.cpp
    src/IrOptimizer.cpp
    src/IrSerializer.cpp
    src/DllPackager.cpp
    src/PeMetadataParser.cpp
    src/SignatureParser.cpp
    src/AssemblyResolver.cpp
    src/IrCompiler.cpp
)

# Create static library for core (reusable by tests)
add_library(ir2cpp_compiler_lib STATIC ${COMPILER_SOURCES})
target_include_directories(ir2cpp_compiler_lib PUBLIC include)

# Compiler-specific flags
# /utf-8 设为 PUBLIC，确保所有链接 ir2cpp_compiler_lib 的目标（包括 ir2cpp_compiler 可执行文件）都能正确处理含中文的头文件 
if(MSVC)
    target_compile_options(ir2cpp_compiler_lib PUBLIC /utf-8)
    target_compile_options(ir2cpp_compiler_lib PRIVATE /W4 /WX-)
else()
    target_compile_options(ir2cpp_compiler_lib PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Create executable
add_executable(ir2cpp_compiler src/main.cpp)
target_link_libraries(ir2cpp_compiler PRIVATE ir2cpp_compiler_lib)
