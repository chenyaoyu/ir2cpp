#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "Interpreter.h"

#include <mutex>
#include <functional>

namespace ir2cpp_runtime
{

    /**
     * 泛型方法实例化键
     * 用于唯一标识一个泛型方法实例化（原始方法 + 类型参数组合）
     */
    struct FGenericMethodKey
    {
        int32_t OriginalMethodIndex;      // 原始泛型方法定义索引
        bool bIsMemberRef;                // 原始方法索引是否为MemberRef（true=MemberRef，false=MethodDef）
        TArray<int32_t> TypeArguments;    // 类型参数索引列表

        /** 比较运算符，用于TMap键查找 */
        bool operator==(const FGenericMethodKey& Other) const
        {
            if (OriginalMethodIndex != Other.OriginalMethodIndex) return false;
            if (bIsMemberRef != Other.bIsMemberRef) return false;
            if (TypeArguments.size() != Other.TypeArguments.size()) return false;
            for (size_t i = 0; i < TypeArguments.size(); ++i)
            {
                if (TypeArguments[i] != Other.TypeArguments[i]) return false;
            }
            return true;
        }
    };

    /** 泛型方法键哈希函数 */
    struct FGenericMethodKeyHash
    {
        size_t operator()(const FGenericMethodKey& Key) const
        {
            size_t Hash = std::hash<int32_t>()(Key.OriginalMethodIndex);
            Hash ^= std::hash<bool>()(Key.bIsMemberRef) + 0x9e3779b9 + (Hash << 6) + (Hash >> 2);
            for (int32_t Arg : Key.TypeArguments)
            {
                Hash ^= std::hash<int32_t>()(Arg) + 0x9e3779b9 + (Hash << 6) + (Hash >> 2);
            }
            return Hash;
        }
    };

    /**
     * 泛型方法实例化条目
     * 存储实例化后的方法信息
     */
    struct FGenericMethodEntry
    {
        int32_t InstantiatedMethodIndex;  // 实例化后的方法索引（指向方法注册表）
        FIrMethodEntry MethodEntry;       // 实例化方法的方法条目
        bool bIsAot;                      // 是否为AOT方法

        /** 默认构造函数 */
        FGenericMethodEntry()
            : InstantiatedMethodIndex(INDEX_NONE)
            , MethodEntry()
            , bIsAot(false)
        {
        }
    };

    /**
     * 泛型方法实例化缓存
     * 管理泛型方法的实例化映射，避免重复实例化
     * 简化版泛型共享：所有类型参数复用原始方法体（引用类型完全兼容，
     * 值类型为占位实现，后续需扩展为类型相关代码生成）
     */
    class FGenericMethodCache
    {
    public:
        /** 获取单例实例 */
        static FGenericMethodCache& Get();

        /**
         * 查找或创建泛型方法实例化
         * @param OriginalMethodIndex 原始泛型方法定义索引
         * @param bIsMemberRef 原始方法索引是否为MemberRef（true=MemberRef，false=MethodDef）
         * @param TypeArgs 类型参数索引数组
         * @param OutEntry 输出实例化方法条目
         * @return true表示找到或创建成功
         */
        bool FindOrCreateInstantiation(int32_t OriginalMethodIndex,
            bool bIsMemberRef,
            const TArray<int32_t>& TypeArgs, FGenericMethodEntry& OutEntry);

        /**
         * 注册已实例化的泛型方法
         * @param Key 泛型方法键
         * @param Entry 实例化方法条目
         */
        void RegisterInstantiation(const FGenericMethodKey& Key, const FGenericMethodEntry& Entry);

        /**
         * 查找已实例化的泛型方法
         * @param Key 泛型方法键
         * @param OutEntry 输出实例化方法条目
         * @return true表示找到
         */
        bool FindInstantiation(const FGenericMethodKey& Key, FGenericMethodEntry& OutEntry) const;

        /** 清空缓存 */
        void Clear();

    private:
        FGenericMethodCache() = default;

        /** 实例化缓存表（使用自定义哈希，直接采用std::unordered_map以传入哈希函数） */
        std::unordered_map<FGenericMethodKey, FGenericMethodEntry, FGenericMethodKeyHash> Cache_;

        /** 互斥锁，保护缓存表的线程安全 */
        mutable std::mutex CacheMutex_;
    };

} // namespace ir2cpp_runtime
