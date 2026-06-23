#include "ir2cpp_runtime/ObjectAllocator.h"
#include "ir2cpp_runtime/TypeRegistry.h"
#include <cstring>

namespace ir2cpp_runtime
{

    FIrObjectAllocator::FIrObjectAllocator()
        : TypeRegistry_(nullptr)
    {
    }

    FIrObjectAllocator::~FIrObjectAllocator()
    {
        // 释放所有已分配的对象
        for (auto& Pair : AllocatedSizes_)
        {
            void* RawPtr = static_cast<uint8_t*>(Pair.first) - sizeof(FIrRuntimeObjectHeader);
            std::free(RawPtr);
        }
        AllocatedSizes_.clear();
    }

    FIrObjectAllocator& FIrObjectAllocator::Get()
    {
        static FIrObjectAllocator Instance;
        return Instance;
    }

    void* FIrObjectAllocator::Allocate(int32_t TypeDefIndex, int32_t InstanceSize)
    {
        if (InstanceSize < 0)
        {
            return nullptr;
        }

        // 通过GC集成分配托管对象
        FIrGCIntegration& Gc = FIrGCIntegration::Get();
        void* ObjPtr = Gc.AllocateObject(TypeDefIndex, InstanceSize);

        if (ObjPtr == nullptr)
        {
            return nullptr;
        }

        // 记录分配大小
        {
            std::lock_guard<std::mutex> Lock(Mutex_);
            size_t TotalSize = sizeof(FIrRuntimeObjectHeader) + static_cast<size_t>(InstanceSize);
            AllocatedSizes_[ObjPtr] = TotalSize;
        }

        return ObjPtr;
    }

    void* FIrObjectAllocator::AllocateArray(int32_t ElementTypeIndex, int32_t Length)
    {
        if (Length < 0)
        {
            return nullptr;
        }

        // 数组数据区大小: Length字段(4字节) + 元素区
        // 元素区大小暂时按指针大小计算（引用类型数组）
        // 实际元素大小应根据ElementTypeIndex查找类型信息
        int32_t ElementSize = static_cast<int32_t>(sizeof(void*));

        // 尝试从类型注册表获取更精确的元素大小
        if (TypeRegistry_ != nullptr)
        {
            FIrRuntimeTypeInfo* TypeInfo = TypeRegistry_->GetRuntimeType(ElementTypeIndex);
            if (TypeInfo != nullptr && TypeInfo->InstanceSize > 0)
            {
                // 值类型使用实际大小，引用类型使用指针大小
                if (TypeInfo->Flags.bIsValueType)
                {
                    ElementSize = TypeInfo->InstanceSize;
                }
            }
        }

        // 数组数据区: [Length:int32][Elements...]
        int32_t DataSize = static_cast<int32_t>(sizeof(int32_t)) + Length * ElementSize;

        // 通过GC集成分配托管对象
        FIrGCIntegration& Gc = FIrGCIntegration::Get();
        void* ObjPtr = Gc.AllocateObject(ElementTypeIndex, DataSize);

        if (ObjPtr == nullptr)
        {
            return nullptr;
        }

        // 写入数组长度
        int32_t* LengthPtr = static_cast<int32_t*>(ObjPtr);
        *LengthPtr = Length;

        // 元素区已由AllocateObject清零

        // 记录分配大小
        {
            std::lock_guard<std::mutex> Lock(Mutex_);
            size_t TotalSize = sizeof(FIrRuntimeObjectHeader) + static_cast<size_t>(DataSize);
            AllocatedSizes_[ObjPtr] = TotalSize;
        }

        return ObjPtr;
    }

    void* FIrObjectAllocator::AllocateString(const FString& Str)
    {
        // 字符串数据区: [Length:int32][UTF16 chars...]
        // 将UTF8字符串转换为UTF16
        int32_t Utf16Len = 0;

        // 计算UTF16字符数量
        // 简单ASCII范围字符1:1映射，多字节字符需要扩展
        TArray<char16_t> Utf16Chars;
        Utf16Chars.reserve(Str.size());

        for (size_t i = 0; i < Str.size(); )
        {
            unsigned char Ch = static_cast<unsigned char>(Str[i]);
            char16_t Utf16Char = 0;

            if (Ch < 0x80)
            {
                // ASCII: 1字节 -> 1个UTF16字符
                Utf16Char = static_cast<char16_t>(Ch);
                i += 1;
            }
            else if ((Ch & 0xE0) == 0xC0)
            {
                // 2字节UTF8 -> 1个UTF16字符
                if (i + 1 < Str.size())
                {
                    Utf16Char = static_cast<char16_t>(((Ch & 0x1F) << 6)
                        | (static_cast<unsigned char>(Str[i + 1]) & 0x3F));
                }
                i += 2;
            }
            else if ((Ch & 0xF0) == 0xE0)
            {
                // 3字节UTF8 -> 1个UTF16字符
                if (i + 2 < Str.size())
                {
                    Utf16Char = static_cast<char16_t>(((Ch & 0x0F) << 12)
                        | ((static_cast<unsigned char>(Str[i + 1]) & 0x3F) << 6)
                        | (static_cast<unsigned char>(Str[i + 2]) & 0x3F));
                }
                i += 3;
            }
            else if ((Ch & 0xF8) == 0xF0)
            {
                // 4字节UTF8 -> 2个UTF16字符（代理对）
                // 简化处理：用替换字符U+FFFD代替
                Utf16Char = 0xFFFD;
                i += 4;
            }
            else
            {
                // 无效UTF8序列，用替换字符
                Utf16Char = 0xFFFD;
                i += 1;
            }

            Utf16Chars.push_back(Utf16Char);
        }

        Utf16Len = static_cast<int32_t>(Utf16Chars.size());

        // 字符串数据区大小: Length字段(4字节) + UTF16字符数据
        int32_t DataSize = static_cast<int32_t>(sizeof(int32_t)) + Utf16Len * static_cast<int32_t>(sizeof(char16_t));

        // 使用特殊的字符串类型索引（-2表示字符串类型）
        const int32_t StringTypeDefIndex = -2;

        // 通过GC集成分配托管对象
        FIrGCIntegration& Gc = FIrGCIntegration::Get();
        void* ObjPtr = Gc.AllocateObject(StringTypeDefIndex, DataSize);

        if (ObjPtr == nullptr)
        {
            return nullptr;
        }

        // 写入字符串长度（UTF16字符数）
        int32_t* LengthPtr = static_cast<int32_t*>(ObjPtr);
        *LengthPtr = Utf16Len;

        // 写入UTF16字符数据
        char16_t* CharsPtr = reinterpret_cast<char16_t*>(LengthPtr + 1);
        if (Utf16Len > 0)
        {
            std::memcpy(CharsPtr, Utf16Chars.data(), Utf16Len * sizeof(char16_t));
        }

        // 记录分配大小
        {
            std::lock_guard<std::mutex> Lock(Mutex_);
            size_t TotalSize = sizeof(FIrRuntimeObjectHeader) + static_cast<size_t>(DataSize);
            AllocatedSizes_[ObjPtr] = TotalSize;
        }

        return ObjPtr;
    }

    void FIrObjectAllocator::Deallocate(void* ObjPtr)
    {
        if (ObjPtr == nullptr)
        {
            return;
        }

        // 从分配大小映射中移除
        {
            std::lock_guard<std::mutex> Lock(Mutex_);
            AllocatedSizes_.erase(ObjPtr);
        }

        // 通过GC集成释放托管对象
        FIrGCIntegration& Gc = FIrGCIntegration::Get();
        Gc.FreeObject(ObjPtr);
    }

    FIrRuntimeObjectHeader* FIrObjectAllocator::GetObjectHeader(void* ObjPtr)
    {
        if (ObjPtr == nullptr)
        {
            return nullptr;
        }

        // 数据指针向前偏移一个Header大小即为Header指针
        return reinterpret_cast<FIrRuntimeObjectHeader*>(
            static_cast<uint8_t*>(ObjPtr) - sizeof(FIrRuntimeObjectHeader));
    }

    void* FIrObjectAllocator::GetObjectData(void* RawPtr)
    {
        if (RawPtr == nullptr)
        {
            return nullptr;
        }

        // 原始分配指针向后偏移一个Header大小即为数据指针
        return static_cast<uint8_t*>(RawPtr) + sizeof(FIrRuntimeObjectHeader);
    }

    int32_t FIrObjectAllocator::GetObjectSize(void* ObjPtr) const
    {
        if (ObjPtr == nullptr)
        {
            return 0;
        }

        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = AllocatedSizes_.find(ObjPtr);
        if (It == AllocatedSizes_.end())
        {
            return 0;
        }

        // 返回实例大小（总大小减去Header大小）
        size_t TotalSize = It->second;
        if (TotalSize <= sizeof(FIrRuntimeObjectHeader))
        {
            return 0;
        }

        return static_cast<int32_t>(TotalSize - sizeof(FIrRuntimeObjectHeader));
    }

    int32_t FIrObjectAllocator::GetObjectTypeDefIndex(void* ObjPtr)
    {
        if (ObjPtr == nullptr)
        {
            return INDEX_NONE;
        }

        FIrRuntimeObjectHeader* Header = GetObjectHeader(ObjPtr);
        if (Header == nullptr)
        {
            return INDEX_NONE;
        }

        return Header->TypeDefIndex;
    }

    int32_t FIrObjectAllocator::GetArrayLength(void* ArrayObjPtr)
    {
        if (ArrayObjPtr == nullptr)
        {
            return 0;
        }

        // 数组数据区起始4字节为Length字段
        int32_t Length = *static_cast<int32_t*>(ArrayObjPtr);
        return Length;
    }

    void* FIrObjectAllocator::GetArrayElements(void* ArrayObjPtr)
    {
        if (ArrayObjPtr == nullptr)
        {
            return nullptr;
        }

        // 元素区起始 = ArrayObjPtr + sizeof(int32_t)
        return static_cast<uint8_t*>(ArrayObjPtr) + sizeof(int32_t);
    }

    int32_t FIrObjectAllocator::GetStringLength(void* StrObjPtr)
    {
        if (StrObjPtr == nullptr)
        {
            return 0;
        }

        // 字符串数据区起始4字节为Length字段
        int32_t Length = *static_cast<int32_t*>(StrObjPtr);
        return Length;
    }

    char16_t* FIrObjectAllocator::GetStringChars(void* StrObjPtr)
    {
        if (StrObjPtr == nullptr)
        {
            return nullptr;
        }

        // UTF16数据起始 = StrObjPtr + sizeof(int32_t)
        return reinterpret_cast<char16_t*>(
            static_cast<uint8_t*>(StrObjPtr) + sizeof(int32_t));
    }

    int32_t FIrObjectAllocator::GetAllocatedCount() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return static_cast<int32_t>(AllocatedSizes_.size());
    }

    void FIrObjectAllocator::SetTypeRegistry(FIrTypeRegistry* TypeRegistry)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        TypeRegistry_ = TypeRegistry;
    }

    FIrTypeRegistry* FIrObjectAllocator::GetTypeRegistry() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return TypeRegistry_;
    }

} // namespace ir2cpp_runtime
