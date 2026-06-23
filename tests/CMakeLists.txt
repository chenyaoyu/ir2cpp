cmake_minimum_required(VERSION 3.16)
project(ir2cpp_e2e_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 基础端到端测试源文件
set(TEST_SOURCES
    cpp/EndToEndTests.cpp
)

# 创建基础端到端测试可执行文件
add_executable(ir2cpp_e2e_tests ${TEST_SOURCES})

# 包含测试框架头文件
target_include_directories(ir2cpp_e2e_tests PRIVATE
    cpp
    ${CMAKE_SOURCE_DIR}/ir2cpp_u3d/include
    ${CMAKE_SOURCE_DIR}/ir2cpp_rt_u3d/include
)

# 链接编译器和运行时库
target_link_libraries(ir2cpp_e2e_tests PRIVATE
    ir2cpp_compiler_lib
    ir2cpp_runtime
)

# 编译器特定标志
if(MSVC)
    target_compile_options(ir2cpp_e2e_tests PRIVATE /utf-8 /W4 /WX-)
else()
    target_compile_options(ir2cpp_e2e_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# DHE热更新测试源文件
set(DHE_TEST_SOURCES
    cpp/DheTests.cpp
)

# 创建DHE测试可执行文件
add_executable(ir2cpp_dhe_tests ${DHE_TEST_SOURCES})

# 包含测试框架头文件
target_include_directories(ir2cpp_dhe_tests PRIVATE
    cpp
    ${CMAKE_SOURCE_DIR}/ir2cpp_u3d/include
    ${CMAKE_SOURCE_DIR}/ir2cpp_rt_u3d/include
)

# 链接编译器和运行时库
target_link_libraries(ir2cpp_dhe_tests PRIVATE
    ir2cpp_compiler_lib
    ir2cpp_runtime
)

# DHE测试编译定义
target_compile_definitions(ir2cpp_dhe_tests PRIVATE DHE_TEST_MAIN)

# 编译器特定标志
if(MSVC)
    target_compile_options(ir2cpp_dhe_tests PRIVATE /utf-8 /W4 /WX-)
else()
    target_compile_options(ir2cpp_dhe_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# 测试命令配置
enable_testing()
add_test(NAME ir2cpp_e2e_tests_all
    COMMAND ir2cpp_e2e_tests --root ${CMAKE_SOURCE_DIR} --category all
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
add_test(NAME ir2cpp_e2e_tests_compiler
    COMMAND ir2cpp_e2e_tests --root ${CMAKE_SOURCE_DIR} --category compiler
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
add_test(NAME ir2cpp_e2e_tests_runtime
    COMMAND ir2cpp_e2e_tests --root ${CMAKE_SOURCE_DIR} --category runtime
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
add_test(NAME ir2cpp_e2e_tests_memorymode
    COMMAND ir2cpp_e2e_tests --root ${CMAKE_SOURCE_DIR} --category memorymode
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
add_test(NAME ir2cpp_dhe_tests
    COMMAND ir2cpp_dhe_tests --root ${CMAKE_SOURCE_DIR}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
