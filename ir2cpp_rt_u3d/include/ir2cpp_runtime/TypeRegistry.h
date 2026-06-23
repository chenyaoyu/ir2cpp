#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "DllFormat.h"
#include <mutex>

namespace ir2cpp_runtime
{

    /**
     * 运行时类型信息结构
     * 存储类型的运行时元数据，用于类型查找、方法调度和对象实例化
     * 版本 3 新增：
     *   - FieldOffsets/FieldTypeIndices 字段偏移和类型索引（用于 struct 参数 ABI 分类）
     *   - HFA 信息（bIsHfa/HfaElementType/HfaElementCount）用于 ARM64 struct 参数传递
     */
    struct FIrRuntimeTypeInfo
    {
        FString Name;                    /**< 类型名称 */
        FString Namespace;               /**< 命名空间 */
        int32_t TypeDefIndex;            /**< 对应的类型定义索引 */
        int32_t ParentTypeIndex;         /**< 父类型索引（-1表示无父类型） */
        int32_t OuterTypeIndex;          /**< 外层类型索引（-1表示非嵌套类型） */
        int32_t InstanceSize;            /**< 实例大小（字节数） */
        int32_t Alignment;               /**< 对齐要求（字节数） */
        FIrRuntimeTypeFlags Flags;       /**< 运行时类型标志 */
        int32_t VirtualMethodCount;      /**< 虚方法数量 */
        TArray<int32_t> FieldIndices;    /**< 字段索引列表 */
        TArray<int32_t> MethodIndices;   /**< 方法索引列表 */
        TArray<int32_t> InterfaceIndices;/**< 接口索引列表 */
        TArray<int32_t> GenericArgIndices;/**< 泛型参数索引列表 */
        void* VTablePtr;                 /**< 虚表指针（运行时初始化） */
        void* StaticFieldsPtr;           /**< 静态字段数据指针（运行时初始化） */
        // 版本 3 新增：字段偏移列表（与 FieldIndices 一一对应），用于 struct 参数提取
        TArray<int32_t> FieldOffsets;    /**< 字段偏移列表 */
        // 版本 3 新增：字段类型索引列表（与 FieldIndices 一一对应），用于 HFA 识别和 ABI 分类
        TArray<int32_t> FieldTypeIndices;/**< 字段类型索引列表 */

        /**
         * 默认构造函数
         */
        FIrRuntimeTypeInfo()
            : TypeDefIndex(INDEX_NONE)
            , ParentTypeIndex(INDEX_NONE)
            , OuterTypeIndex(INDEX_NONE)
            , InstanceSize(0)
            , Alignment(0)
            , VirtualMethodCount(0)
            , VTablePtr(nullptr)
            , StaticFieldsPtr(nullptr)
        {
            std::memset(&Flags, 0, sizeof(Flags));
        }
    };

    /**
     * 类型注册表
     * 管理所有已加载类型的运行时信息，支持按名称和索引查找
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrTypeRegistry
    {
    public:
        /**
         * 注册一个类型到注册表
         * @param TypeInfo 运行时类型信息
         * @return 分配的类型索引，-1表示注册失败
         */
        int32_t RegisterType(const FIrRuntimeTypeInfo& TypeInfo);

        /**
         * 从注册表注销一个类型
         * @param Index 类型索引
         * @return true表示注销成功
         */
        bool UnregisterType(int32_t Index);

        /**
         * 通过全限定名查找类型
         * 全限定名格式为 "Namespace.TypeName"（无命名空间时为 "TypeName"）
         * @param FullName 全限定类型名
         * @return 类型索引，未找到返回-1
         */
        int32_t FindByName(const FString& FullName) const;

        /**
         * 通过类型索引查找类型
         * @param Index 类型索引
         * @return 类型索引（验证有效性），无效返回-1
         */
        int32_t FindByIndex(int32_t Index) const;

        /**
         * 获取运行时类型信息
         * @param Index 类型索引
         * @return 运行时类型信息指针，索引无效时返回nullptr
         */
        FIrRuntimeTypeInfo* GetRuntimeType(int32_t Index);

        /**
         * 获取运行时类型信息（const版本）
         * @param Index 类型索引
         * @return 运行时类型信息指针，索引无效时返回nullptr
         */
        const FIrRuntimeTypeInfo* GetRuntimeType(int32_t Index) const;

        /**
         * 获取已注册类型数量
         * @return 类型数量
         */
        int32_t GetTypeCount() const;

        /**
         * 清空所有已注册的类型
         */
        void Clear();

    private:
        TArray<FIrRuntimeTypeInfo> Types_;               /**< 类型信息数组 */
        TMap<FString, int32_t> NameToIndexMap_;          /**< 全限定名到索引的映射 */
        mutable std::mutex Mutex_;                        /**< 线程安全互斥锁 */
    };

} // namespace ir2cpp_runtime
