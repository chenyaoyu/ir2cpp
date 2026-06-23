#include "ir2cpp_runtime/StaticFieldStorage.h"
#include <cstring>

namespace ir2cpp_runtime
{

    FIrStaticFieldStorage::FIrStaticFieldStorage()
    {
    }

    FIrStaticFieldStorage::~FIrStaticFieldStorage()
    {
        Clear();
    }

    FIrStaticFieldStorage& FIrStaticFieldStorage::Get()
    {
        static FIrStaticFieldStorage Instance;
        return Instance;
    }

    FIrRuntimeValue FIrStaticFieldStorage::GetFieldValue(int32_t FieldIndex)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = FieldValues_.find(FieldIndex);
        if (It != FieldValues_.end())
        {
            return It->second;
        }

        // 未初始化的字段返回零值
        FIrRuntimeValue ZeroVal;
        std::memset(&ZeroVal, 0, sizeof(FIrRuntimeValue));
        return ZeroVal;
    }

    void FIrStaticFieldStorage::SetFieldValue(int32_t FieldIndex, const FIrRuntimeValue& Value)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        FieldValues_[FieldIndex] = Value;
        InitializedFields_.insert(FieldIndex);
    }

    bool FIrStaticFieldStorage::IsFieldInitialized(int32_t FieldIndex) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        return InitializedFields_.find(FieldIndex) != InitializedFields_.end();
    }

    void FIrStaticFieldStorage::Clear()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        FieldValues_.clear();
        InitializedFields_.clear();
    }

} // namespace ir2cpp_runtime
