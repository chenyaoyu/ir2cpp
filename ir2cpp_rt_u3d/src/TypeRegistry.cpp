#include "ir2cpp_runtime/TypeRegistry.h"

namespace ir2cpp_runtime
{

    int32_t FIrTypeRegistry::RegisterType(const FIrRuntimeTypeInfo& TypeInfo)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        // 构建全限定名
        FString FullName;
        if (!TypeInfo.Namespace.empty())
        {
            FullName = TypeInfo.Namespace + "." + TypeInfo.Name;
        }
        else
        {
            FullName = TypeInfo.Name;
        }

        // 检查是否已存在同名类型
        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end())
        {
            // 已存在，更新现有条目
            int32_t ExistIndex = It->second;
            Types_[ExistIndex] = TypeInfo;
            return ExistIndex;
        }

        // 添加新类型
        int32_t NewIndex = static_cast<int32_t>(Types_.size());
        Types_.push_back(TypeInfo);
        NameToIndexMap_[FullName] = NewIndex;
        return NewIndex;
    }

    bool FIrTypeRegistry::UnregisterType(int32_t Index)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Types_.size()))
        {
            return false;
        }

        // 从名称映射中移除
        const FIrRuntimeTypeInfo& TypeInfo = Types_[Index];
        FString FullName;
        if (!TypeInfo.Namespace.empty())
        {
            FullName = TypeInfo.Namespace + "." + TypeInfo.Name;
        }
        else
        {
            FullName = TypeInfo.Name;
        }

        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end() && It->second == Index)
        {
            NameToIndexMap_.erase(It);
        }

        // 标记为无效（将TypeDefIndex设为-1）
        Types_[Index].TypeDefIndex = INDEX_NONE;
        Types_[Index].Name.clear();
        Types_[Index].Namespace.clear();

        return true;
    }

    int32_t FIrTypeRegistry::FindByName(const FString& FullName) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end())
        {
            // 验证索引有效性
            int32_t Index = It->second;
            if (Index >= 0 && Index < static_cast<int32_t>(Types_.size())
                && Types_[Index].TypeDefIndex != INDEX_NONE)
            {
                return Index;
            }
        }
        return INDEX_NONE;
    }

    int32_t FIrTypeRegistry::FindByIndex(int32_t Index) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Types_.size()))
        {
            return INDEX_NONE;
        }

        if (Types_[Index].TypeDefIndex == INDEX_NONE)
        {
            return INDEX_NONE;
        }

        return Index;
    }

    FIrRuntimeTypeInfo* FIrTypeRegistry::GetRuntimeType(int32_t Index)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Types_.size()))
        {
            return nullptr;
        }

        if (Types_[Index].TypeDefIndex == INDEX_NONE)
        {
            return nullptr;
        }

        return &Types_[Index];
    }

    const FIrRuntimeTypeInfo* FIrTypeRegistry::GetRuntimeType(int32_t Index) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Types_.size()))
        {
            return nullptr;
        }

        if (Types_[Index].TypeDefIndex == INDEX_NONE)
        {
            return nullptr;
        }

        return &Types_[Index];
    }

    int32_t FIrTypeRegistry::GetTypeCount() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return static_cast<int32_t>(Types_.size());
    }

    void FIrTypeRegistry::Clear()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        Types_.clear();
        NameToIndexMap_.clear();
    }

} // namespace ir2cpp_runtime
