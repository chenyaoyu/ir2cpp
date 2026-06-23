cmake_minimum_required(VERSION 3.16)
project(ir2cpp_runtime LANGUAGES CXX ASM)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Build options
option(IR2CPP_BUILD_SHARED "Build as shared library" OFF)
option(IR2CPP_PLATFORM_IOS "Build for iOS" OFF)
option(IR2CPP_PLATFORM_ANDROID "Build for Android" OFF)

# Architecture detection
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    set(IR2CPP_ARCH_ARM64 ON)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set(IR2CPP_ARCH_X64 ON)
endif()

# Source files
set(RUNTIME_SOURCES
    src/IrDeserializer.cpp
    src/MetadataLoader.cpp
    src/TypeRegistry.cpp
    src/MethodRegistry.cpp
    src/FieldRegistry.cpp
    src/Interpreter.cpp
    src/InstHandlers.cpp
    src/StackFrame.cpp
    src/CallDispatcher.cpp
    src/GenericMethodCache.cpp
    src/RuntimeSignatureParser.cpp
    src/StaticFieldStorage.cpp
    src/UnityInterop.cpp
    src/bridge/AotBridge.cpp
    src/dhe/DheManager.cpp
    src/dhe/VersionChecker.cpp
    src/dhe/DllLoader.cpp
    src/dhe/VTablePatcher.cpp
    src/gc/GCIntegration.cpp
    src/gc/ObjectAllocator.cpp
    src/gc/WriteBarrier.cpp
    src/IrRuntime.cpp
)

# Architecture-specific trampoline sources
if(IR2CPP_ARCH_X64)
    list(APPEND RUNTIME_SOURCES src/arch/TrampolineX64.cpp)
elseif(IR2CPP_ARCH_ARM64)
    list(APPEND RUNTIME_SOURCES src/arch/TrampolineARM64.cpp)
endif()

# Library type
if(IR2CPP_BUILD_SHARED)
    add_library(ir2cpp_runtime SHARED ${RUNTIME_SOURCES})
    target_compile_definitions(ir2cpp_runtime PRIVATE IR2CPP_RUNTIME_EXPORTS)
else()
    add_library(ir2cpp_runtime STATIC ${RUNTIME_SOURCES})
endif()

target_include_directories(ir2cpp_runtime PUBLIC include)

# Platform-specific settings
if(IR2CPP_PLATFORM_IOS)
    target_compile_definitions(ir2cpp_runtime PRIVATE IR2CPP_PLATFORM_IOS)
    # iOS: no JIT, interpretation only
    target_compile_definitions(ir2cpp_runtime PRIVATE IR2CPP_NO_JIT)
endif()

if(IR2CPP_PLATFORM_ANDROID)
    target_compile_definitions(ir2cpp_runtime PRIVATE IR2CPP_PLATFORM_ANDROID)
endif()

# Architecture compile definitions
if(IR2CPP_ARCH_ARM64)
    target_compile_definitions(ir2cpp_runtime PRIVATE IR2CPP_ARCH_ARM64)
endif()
if(IR2CPP_ARCH_X64)
    target_compile_definitions(ir2cpp_runtime PRIVATE IR2CPP_ARCH_X64)
endif()

# Compiler-specific flags
if(MSVC)
    target_compile_options(ir2cpp_runtime PRIVATE /utf-8 /W4 /WX-)
else()
    target_compile_options(ir2cpp_runtime PRIVATE -Wall -Wextra -Wno-unused-parameter -fvisibility=hidden)
    # iOS/Android: no RTTI, no exceptions (for smaller binary)
    if(IR2CPP_PLATFORM_IOS OR IR2CPP_PLATFORM_ANDROID)
        target_compile_options(ir2cpp_runtime PRIVATE -fno-rtti -fno-exceptions)
    endif()
endif()

# Link platform libraries
if(UNIX)
    target_link_libraries(ir2cpp_runtime PRIVATE dl)
endif()
