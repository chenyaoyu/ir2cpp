#include "ir2cpp_runtime/FieldRegistry.h"

namespace ir2cpp_runtime
{

    int32_t FIrFieldRegistry::RegisterField(const FIrRuntimeFieldInfo& FieldInfo)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        // 构建字段全限定名
        // 格式为 "DeclaringTypeIndex::FieldName"
        FString FullName = std::to_string(FieldInfo.DeclaringTypeIndex) + "::" + FieldInfo.Name;

        // 检查是否已存在同名字段
        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end())
        {
            // 已存在，更新现有条目
            int32_t ExistIndex = It->second;
            Fields_[ExistIndex] = FieldInfo;
            return ExistIndex;
        }

        // 添加新字段
        int32_t NewIndex = static_cast<int32_t>(Fields_.size());
        Fields_.push_back(FieldInfo);
        NameToIndexMap_[FullName] = NewIndex;
        return NewIndex;
    }

    bool FIrFieldRegistry::UnregisterField(int32_t Index)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Fields_.size()))
        {
            return false;
        }

        // 从名称映射中移除
        const FIrRuntimeFieldInfo& FieldInfo = Fields_[Index];
        FString FullName = std::to_string(FieldInfo.DeclaringTypeIndex) + "::" + FieldInfo.Name;

        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end() && It->second == Index)
        {
            NameToIndexMap_.erase(It);
        }

        // 标记为无效
        Fields_[Index].FieldDefIndex = INDEX_NONE;
        Fields_[Index].Name.clear();

        return true;
    }

    int32_t FIrFieldRegistry::FindByName(const FString& FullName) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = NameToIndexMap_.find(FullName);
        if (It != NameToIndexMap_.end())
        {
            int32_t Index = It->second;
            if (Index >= 0 && Index < static_cast<int32_t>(Fields_.size())
                && Fields_[Index].FieldDefIndex != INDEX_NONE)
            {
                return Index;
            }
        }
        return INDEX_NONE;
    }

    int32_t FIrFieldRegistry::FindByIndex(int32_t Index) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Fields_.size()))
        {
            return INDEX_NONE;
        }

        if (Fields_[Index].FieldDefIndex == INDEX_NONE)
        {
            return INDEX_NONE;
        }

        return Index;
    }

    FIrRuntimeFieldInfo* FIrFieldRegistry::GetRuntimeField(int32_t Index)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Fields_.size()))
        {
            return nullptr;
        }

        if (Fields_[Index].FieldDefIndex == INDEX_NONE)
        {
            return nullptr;
        }

        return &Fields_[Index];
    }

    const FIrRuntimeFieldInfo* FIrFieldRegistry::GetRuntimeField(int32_t Index) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (Index < 0 || Index >= static_cast<int32_t>(Fields_.size()))
        {
            return nullptr;
        }

        if (Fields_[Index].FieldDefIndex == INDEX_NONE)
        {
            return nullptr;
        }

        return &Fields_[Index];
    }

    int32_t FIrFieldRegistry::GetFieldCount() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return static_cast<int32_t>(Fields_.size());
    }

    void FIrFieldRegistry::Clear()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        Fields_.clear();
        NameToIndexMap_.clear();
    }

} // namespace ir2cpp_runtime
