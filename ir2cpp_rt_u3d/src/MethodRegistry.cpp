#include "ir2cpp_runtime/MethodRegistry.h"

namespace ir2cpp_runtime
{

    int32_t FIrMethodRegistry::RegisterMethod(const FIrRuntimeMethodInfo& MethodInfo)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        // 构建方法全限定名：需要从声明类型获取命名空间和类型名
        // 格式为 "DeclaringTypeIndex::MethodName"
        // 由于注册时可能类型信息尚未完全加载，使用索引构建临时键
        FString FullName = std::to_string(MethodInfo.DeclaringTypeIndex) + "::" + MethodInfo.Name;

        // 检查是否已存在同名方法
        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end())
        {
            // 已存在，更新现有条目
            int32_t ExistIndex = It->second;
            Methods_[ExistIndex] = MethodInfo;
            return ExistIndex;
        }

        // 添加新方法
        int32_t NewIndex = static_cast<int32_t>(Methods_.size());
        Methods_.push_back(MethodInfo);
        NameToIndexMap_[FullName] = NewIndex;
        return NewIndex;
    }

    bool FIrMethodRegistry::UnregisterMethod(int32_t Index)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Methods_.size()))
        {
            return false;
        }

        // 从名称映射中移除
        const FIrRuntimeMethodInfo& MethodInfo = Methods_[Index];
        FString FullName = std::to_string(MethodInfo.DeclaringTypeIndex) + "::" + MethodInfo.Name;

        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end() && It->second == Index)
        {
            NameToIndexMap_.erase(It);
        }

        // 标记为无效
        Methods_[Index].MethodDefIndex = INDEX_NONE;
        Methods_[Index].Name.clear();

        return true;
    }

    int32_t FIrMethodRegistry::FindByName(const FString& FullName) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end())
        {
            int32_t Index = It->second;
            if (Index >= 0 && Index < static_cast<int32_t>(Methods_.size())
                && Methods_[Index].MethodDefIndex != INDEX_NONE)
            {
                return Index;
            }
        }
        return INDEX_NONE;
    }

    int32_t FIrMethodRegistry::FindByIndex(int32_t Index) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Methods_.size()))
        {
            return INDEX_NONE;
        }

        if (Methods_[Index].MethodDefIndex == INDEX_NONE)
        {
            return INDEX_NONE;
        }

        return Index;
    }

    bool FIrMethodRegistry::GetMethodBody(int32_t Index, const TArray<uint8_t>& IrCodeData,
        int32_t& OutOffset, int32_t& OutSize) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Methods_.size()))
        {
            return false;
        }

        const FIrRuntimeMethodInfo& MethodInfo = Methods_[Index];

        // 检查方法是否为解释执行方法
        if (MethodInfo.IrCodeOffset < 0)
        {
            return false; // AOT方法，无IR代码体
        }

        // 检查IR代码数据范围
        if (MethodInfo.IrCodeOffset + MethodInfo.IrCodeSize > static_cast<int32_t>(IrCodeData.size()))
        {
            return false;
        }

        OutOffset = MethodInfo.IrCodeOffset;
        OutSize = MethodInfo.IrCodeSize;
        return true;
    }

    FIrRuntimeMethodInfo* FIrMethodRegistry::GetRuntimeMethod(int32_t Index)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Methods_.size()))
        {
            return nullptr;
        }

        if (Methods_[Index].MethodDefIndex == INDEX_NONE)
        {
            return nullptr;
        }

        return &Methods_[Index];
    }

    const FIrRuntimeMethodInfo* FIrMethodRegistry::GetRuntimeMethod(int32_t Index) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Methods_.size()))
        {
            return nullptr;
        }

        if (Methods_[Index].MethodDefIndex == INDEX_NONE)
        {
            return nullptr;
        }

        return &Methods_[Index];
    }

    int32_t FIrMethodRegistry::GetMethodCount() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return static_cast<int32_t>(Methods_.size());
    }

    void FIrMethodRegistry::Clear()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        Methods_.clear();
        NameToIndexMap_.clear();
    }

} // namespace ir2cpp_runtime
