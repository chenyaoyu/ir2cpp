#pragma once

/**
 * ir2cpp_runtime 运行时端平台配置
 * 替换UE的CoreMinimal.h，使用标准C++库
 * 适配Unity/C#热更新场景
 * 与编译器端 IrPlatform.h 保持同步，命名空间使用 ir2cpp_runtime
 */

/* CPU架构检测宏，用于条件编译平台相关的汇编跳板代码 */
/* 注意：CMakeLists.txt可能已通过target_compile_definitions定义这些宏， */
/* 此处使用#ifndef保护避免重定义警告 */
#if !defined(IR2CPP_ARCH_ARM64) && (defined(__arm64__) || defined(__aarch64__) || defined(_M_ARM64))
    #define IR2CPP_ARCH_ARM64 1
#endif
#if !defined(IR2CPP_ARCH_X64) && (defined(__x86_64__) || defined(_M_X64))
    #define IR2CPP_ARCH_X64 1
#endif
#if !defined(IR2CPP_ARCH_X86) && (defined(__i386__) || defined(_M_IX86))
    #define IR2CPP_ARCH_X86 1
#endif
#if !defined(IR2CPP_ARCH_ARM32) && (defined(__arm__) || defined(_M_ARM))
    #define IR2CPP_ARCH_ARM32 1
#endif

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <cassert>
#include <cmath>

#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <set>
#include <array>
#include <deque>
#include <memory>
#include <functional>
#include <algorithm>
#include <stdexcept>
#include <optional>
#include <variant>
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <filesystem>

// ============ 平台检测宏 ============

/** Windows平台 */
#if defined(_WIN32) || defined(_WIN64)
    #define IR2CPP_PLATFORM_WINDOWS 1
    #if defined(_WIN64)
        #define IR2CPP_ARCH_X64 1
    #else
        #define IR2CPP_ARCH_X86 1
    #endif
#endif

/** macOS平台 */
#if defined(__APPLE__) && defined(__MACH__)
    #include <TargetConditionals.h>
    #if TARGET_OS_IPHONE || TARGET_OS_SIMULATOR
        #define IR2CPP_PLATFORM_IOS 1
    #else
        #define IR2CPP_PLATFORM_MACOS 1
    #endif
    #if defined(__aarch64__)
        #define IR2CPP_ARCH_ARM64 1
    #elif defined(__x86_64__)
        #define IR2CPP_ARCH_X64 1
    #endif
#endif

/** Android平台 */
#if defined(__ANDROID__)
    #define IR2CPP_PLATFORM_ANDROID 1
    #if defined(__aarch64__)
        #define IR2CPP_ARCH_ARM64 1
    #elif defined(__x86_64__)
        #define IR2CPP_ARCH_X64 1
    #elif defined(__i386__)
        #define IR2CPP_ARCH_X86 1
    #endif
#endif

/** Linux平台 */
#if defined(__linux__) && !defined(__ANDROID__)
    #define IR2CPP_PLATFORM_LINUX 1
    #if defined(__aarch64__)
        #define IR2CPP_ARCH_ARM64 1
    #elif defined(__x86_64__)
        #define IR2CPP_ARCH_X64 1
    #endif
#endif

// ============ JIT能力检测 ============

/** iOS平台禁止JIT */
#if defined(IR2CPP_PLATFORM_IOS)
    #define IR2CPP_NO_JIT 1
#endif

// ============ 内联汇编语法检测 ============

/** MSVC使用内联汇编语法 */
#if defined(_MSC_VER)
    #define IR2CPP_ASM_MSVC 1
#elif defined(__GNUC__) || defined(__clang__)
    #define IR2CPP_ASM_GNU 1
#endif

// ============ 调用约定相关 ============

#if defined(IR2CPP_ARCH_X64)
    #if defined(IR2CPP_PLATFORM_WINDOWS)
        /** Windows x64调用约定：RCX/RDX/R8/R9传递前4个参数，返回值在RAX */
        #define IR2CPP_CC_X64_WIN 1
    #else
        /** System V x64调用约定：RDI/RSI/RDX/RCX/R8/R9传递前6个参数，返回值在RAX */
        #define IR2CPP_CC_X64_SYSV 1
    #endif
#elif defined(IR2CPP_ARCH_ARM64)
    /** ARM64调用约定：X0-X7传递前8个参数，返回值在X0 */
    #define IR2CPP_CC_ARM64 1
#endif

namespace ir2cpp_runtime
{

    /** 动态数组模板，替代UE的TArray */
    template <typename T>
    using TArray = std::vector<T>;

    /** 字符串类型，替代UE的FString */
    using FString = std::string;

    /** 宽字符串类型，替代UE的FName */
    using FWideString = std::wstring;

    /** 哈希映射，替代UE的TMap */
    template <typename K, typename V>
    using TMap = std::unordered_map<K, V>;

    /** 集合，替代UE的TSet */
    template <typename T>
    using TSet = std::unordered_set<T>;

    /** 共享指针，替代UE的TSharedPtr */
    template <typename T>
    using TSharedPtr = std::shared_ptr<T>;

    /** 唯一指针，替代UE的TUniquePtr */
    template <typename T>
    using TUniquePtr = std::unique_ptr<T>;

    /** 无效索引常量，替代UE的INDEX_NONE */
    constexpr int32_t INDEX_NONE = -1;

    /** 格式化字符串工具函数 */
    template <typename... TArgs>
    FString FormatString(const char* Fmt, TArgs... InArgs)
    {
        char Buf[4096];
        snprintf(Buf, sizeof(Buf), Fmt, InArgs...);
        return FString(Buf);
    }

} // namespace ir2cpp_runtime
