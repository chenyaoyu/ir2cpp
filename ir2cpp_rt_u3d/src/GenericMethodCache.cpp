#include "ir2cpp_runtime/GenericMethodCache.h"
#include "ir2cpp_runtime/CallDispatcher.h"

namespace ir2cpp_runtime
{

    /** 获取单例实例 */
    FGenericMethodCache& FGenericMethodCache::Get()
    {
        // 使用局部静态变量保证线程安全的单例初始化
        static FGenericMethodCache Instance;
        return Instance;
    }

    bool FGenericMethodCache::FindOrCreateInstantiation(int32_t OriginalMethodIndex,
        bool bIsMemberRef,
        const TArray<int32_t>& TypeArgs, FGenericMethodEntry& OutEntry)
    {
        // 构造查找键
        FGenericMethodKey Key;
        Key.OriginalMethodIndex = OriginalMethodIndex;
        Key.bIsMemberRef = bIsMemberRef;
        Key.TypeArguments = TypeArgs;

        // 第一次尝试：加锁查找缓存，命中则直接返回
        {
            std::lock_guard<std::mutex> Lock(CacheMutex_);
            auto It = Cache_.find(Key);
            if (It != Cache_.end())
            {
                OutEntry = It->second;
                return true;
            }
        }

        // 缓存未命中：创建新的实例化条目
        // 简化版泛型共享策略：所有类型参数复用原始方法体
        // 引用类型完全兼容（均为指针），值类型为占位实现
        FGenericMethodEntry NewEntry;
        NewEntry.InstantiatedMethodIndex = OriginalMethodIndex;
        NewEntry.bIsAot = false;

        // 从解释器方法注册表获取原始方法条目，复用其方法体
        // 当bIsMemberRef为true时，OriginalMethodIndex为MemberRef索引，
        // 当前运行时无MemberRef表，暂按原索引查找，后续扩展MemberRef解析 
        FIrInterpreter* Interpreter = FIrCallDispatcher::GetInterpreter();
        if (Interpreter != nullptr)
        {
            FIrMethodEntry* OrigEntry = Interpreter->FindMethodEntry(OriginalMethodIndex);
            if (OrigEntry != nullptr)
            {
                // 复用原始方法体（简化版共享：未做类型相关代码生成）
                NewEntry.MethodEntry = *OrigEntry;
                NewEntry.bIsAot = OrigEntry->bIsAot;
            }
        }

        // 加锁写入缓存并返回
        {
            std::lock_guard<std::mutex> Lock(CacheMutex_);
            // 双重检查：防止并发场景下其他线程已写入
            auto It = Cache_.find(Key);
            if (It != Cache_.end())
            {
                OutEntry = It->second;
                return true;
            }
            Cache_[Key] = NewEntry;
            OutEntry = NewEntry;
            return true;
        }
    }

    void FGenericMethodCache::RegisterInstantiation(const FGenericMethodKey& Key, const FGenericMethodEntry& Entry)
    {
        // 加锁写入缓存
        std::lock_guard<std::mutex> Lock(CacheMutex_);
        Cache_[Key] = Entry;
    }

    bool FGenericMethodCache::FindInstantiation(const FGenericMethodKey& Key, FGenericMethodEntry& OutEntry) const
    {
        // 加锁只读查找
        std::lock_guard<std::mutex> Lock(CacheMutex_);
        auto It = Cache_.find(Key);
        if (It != Cache_.end())
        {
            OutEntry = It->second;
            return true;
        }
        return false;
    }

    void FGenericMethodCache::Clear()
    {
        // 加锁清空缓存
        std::lock_guard<std::mutex> Lock(CacheMutex_);
        Cache_.clear();
    }

} // namespace ir2cpp_runtime
