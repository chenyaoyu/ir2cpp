#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "GCIntegration.h"
#include <mutex>

namespace ir2cpp_runtime
{

    /** FIrTypeRegistry 前向声明（避免循环包含） */
    class FIrTypeRegistry;

    /**
     * 对象分配器
     * 负责IR运行时对象的分配、释放和内存管理
     * 对象内存布局: [FIrRuntimeObjectHeader][Data area]
     * 数组布局: [Header][Length:int32][Elements...]
     * 字符串布局: [Header][Length:int32][UTF16 chars...]
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrObjectAllocator
    {
    public:
        /**
         * 获取对象分配器单例
         * @return 对象分配器实例引用
         */
        static FIrObjectAllocator& Get();

        /**
         * 分配一个新对象
         * 内存布局: [FIrRuntimeObjectHeader][InstanceSize字节数据]
         * 返回数据区域指针（Header之后）
         * @param TypeDefIndex 类型定义索引
         * @param InstanceSize 实例数据大小（不含Header）
         * @return 对象数据指针，分配失败返回nullptr
         */
        void* Allocate(int32_t TypeDefIndex, int32_t InstanceSize);

        /**
         * 分配一个数组对象
         * 内存布局: [FIrRuntimeObjectHeader][Length:int32][ElementCount * ElementSize字节数据]
         * @param ElementTypeIndex 元素类型定义索引
         * @param Length 数组长度
         * @return 数组对象数据指针（指向Length字段），分配失败返回nullptr
         */
        void* AllocateArray(int32_t ElementTypeIndex, int32_t Length);

        /**
         * 分配一个字符串对象
         * 内存布局: [FIrRuntimeObjectHeader][Length:int32][UTF16 chars...]
         * @param Str 字符串内容
         * @return 字符串对象数据指针（指向Length字段），分配失败返回nullptr
         */
        void* AllocateString(const FString& Str);

        /**
         * 释放一个对象
         * @param ObjPtr 对象数据指针
         */
        void Deallocate(void* ObjPtr);

        /**
         * 从对象数据指针获取对象头部
         * DataPtr向前偏移sizeof(FIrRuntimeObjectHeader)即为Header
         * @param ObjPtr 对象数据指针
         * @return 对象头部指针，ObjPtr为nullptr时返回nullptr
         */
        static FIrRuntimeObjectHeader* GetObjectHeader(void* ObjPtr);

        /**
         * 从原始分配指针获取对象数据指针
         * RawPtr向后偏移sizeof(FIrRuntimeObjectHeader)即为数据区
         * @param RawPtr 原始分配指针
         * @return 对象数据指针，RawPtr为nullptr时返回nullptr
         */
        static void* GetObjectData(void* RawPtr);

        /**
         * 获取对象实例大小（不含Header）
         * 通过Header中的TypeDefIndex查找类型信息获取InstanceSize
         * @param ObjPtr 对象数据指针
         * @return 实例大小（字节），无效对象返回0
         */
        int32_t GetObjectSize(void* ObjPtr) const;

        /**
         * 获取对象的类型定义索引
         * @param ObjPtr 对象数据指针
         * @return 类型定义索引，无效对象返回INDEX_NONE
         */
        static int32_t GetObjectTypeDefIndex(void* ObjPtr);

        /**
         * 获取数组长度
         * 数组数据区起始4字节为Length字段
         * @param ArrayObjPtr 数组对象数据指针
         * @return 数组长度，无效指针返回0
         */
        static int32_t GetArrayLength(void* ArrayObjPtr);

        /**
         * 获取数组元素指针
         * 元素区起始 = ArrayObjPtr + sizeof(int32_t)
         * @param ArrayObjPtr 数组对象数据指针
         * @return 元素区起始指针
         */
        static void* GetArrayElements(void* ArrayObjPtr);

        /**
         * 获取字符串长度
         * 字符串数据区起始4字节为Length字段（UTF16字符数）
         * @param StrObjPtr 字符串对象数据指针
         * @return 字符串长度（UTF16字符数），无效指针返回0
         */
        static int32_t GetStringLength(void* StrObjPtr);

        /**
         * 获取字符串UTF16数据指针
         * UTF16数据起始 = StrObjPtr + sizeof(int32_t)
         * @param StrObjPtr 字符串对象数据指针
         * @return UTF16字符数据指针
         */
        static char16_t* GetStringChars(void* StrObjPtr);

        /**
         * 获取已分配对象总数
         * @return 对象数量
         */
        int32_t GetAllocatedCount() const;

        /**
         * 设置类型注册表指针
         * ObjectAllocator通过此指针查询类型的实例大小等信息
         * @param TypeRegistry 类型注册表指针（外部管理生命周期）
         */
        void SetTypeRegistry(FIrTypeRegistry* TypeRegistry);

        /**
         * 获取类型注册表指针
         * @return 类型注册表指针，未设置时返回nullptr
         */
        FIrTypeRegistry* GetTypeRegistry() const;

    private:
        /**
         * 默认构造函数（单例模式，私有）
         */
        FIrObjectAllocator();

        /**
         * 析构函数
         */
        ~FIrObjectAllocator();

        /**
         * 禁止拷贝构造
         */
        FIrObjectAllocator(const FIrObjectAllocator&) = delete;

        /**
         * 禁止赋值
         */
        FIrObjectAllocator& operator=(const FIrObjectAllocator&) = delete;

        /** 已分配对象大小映射：ObjPtr -> 总分配大小（含Header） */
        TMap<void*, size_t> AllocatedSizes_;

        /** 类型注册表指针（外部管理生命周期） */
        FIrTypeRegistry* TypeRegistry_;

        /** 线程安全互斥锁 */
        mutable std::mutex Mutex_;
    };

} // namespace ir2cpp_runtime
