#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "DllFormat.h"
#include <mutex>

namespace ir2cpp_runtime
{

    /**
     * 运行时字段信息结构
     * 存储字段的运行时元数据，用于字段访问和对象布局
     */
    struct FIrRuntimeFieldInfo
    {
        FString Name;                    /**< 字段名称 */
        int32_t FieldDefIndex;           /**< 对应的字段定义索引 */
        int32_t DeclaringTypeIndex;      /**< 声明类型索引 */
        int32_t FieldTypeIndex;          /**< 字段类型索引 */
        int32_t Offset;                  /**< 字段在实例中的偏移（字节） */
        uint32_t Flags;                  /**< 字段标志（对应FieldAttributes） */

        /**
         * 默认构造函数
         */
        FIrRuntimeFieldInfo()
            : FieldDefIndex(INDEX_NONE)
            , DeclaringTypeIndex(INDEX_NONE)
            , FieldTypeIndex(INDEX_NONE)
            , Offset(0)
            , Flags(0)
        {
        }
    };

    /**
     * 字段注册表
     * 管理所有已加载字段的运行时信息，支持按名称和索引查找
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrFieldRegistry
    {
    public:
        /**
         * 注册一个字段到注册表
         * @param FieldInfo 运行时字段信息
         * @return 分配的字段索引，-1表示注册失败
         */
        int32_t RegisterField(const FIrRuntimeFieldInfo& FieldInfo);

        /**
         * 从注册表注销一个字段
         * @param Index 字段索引
         * @return true表示注销成功
         */
        bool UnregisterField(int32_t Index);

        /**
         * 通过字段全限定名查找字段
         * 全限定名格式为 "Namespace.TypeName::FieldName"
         * @param FullName 字段全限定名
         * @return 字段索引，未找到返回-1
         */
        int32_t FindByName(const FString& FullName) const;

        /**
         * 通过字段索引查找字段
         * @param Index 字段索引
         * @return 字段索引（验证有效性），无效返回-1
         */
        int32_t FindByIndex(int32_t Index) const;

        /**
         * 获取运行时字段信息
         * @param Index 字段索引
         * @return 运行时字段信息指针，索引无效时返回nullptr
         */
        FIrRuntimeFieldInfo* GetRuntimeField(int32_t Index);

        /**
         * 获取运行时字段信息（const版本）
         * @param Index 字段索引
         * @return 运行时字段信息指针，索引无效时返回nullptr
         */
        const FIrRuntimeFieldInfo* GetRuntimeField(int32_t Index) const;

        /**
         * 获取已注册字段数量
         * @return 字段数量
         */
        int32_t GetFieldCount() const;

        /**
         * 清空所有已注册的字段
         */
        void Clear();

    private:
        TArray<FIrRuntimeFieldInfo> Fields_;              /**< 字段信息数组 */
        TMap<FString, int32_t> NameToIndexMap_;           /**< 全限定名到索引的映射 */
        mutable std::mutex Mutex_;                         /**< 线程安全互斥锁 */
    };

} // namespace ir2cpp_runtime
