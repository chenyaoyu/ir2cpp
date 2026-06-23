#pragma once

/**
 * ir2cpp 编译器端平台配置
 * 替换UE的CoreMinimal.h，使用标准C++库
 * 适配Unity/C#热更新场景
 */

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

namespace ir2cpp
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

} // namespace ir2cpp
