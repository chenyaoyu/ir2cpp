#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include <mutex>

namespace ir2cpp_runtime
{

    /**
     * 静态字段存储
     * 管理所有类型的静态字段值，按字段索引存储和读取
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrStaticFieldStorage
    {
    public:
        /**
         * 获取静态字段存储单例
         * @return 静态字段存储实例引用
         */
        static FIrStaticFieldStorage& Get();

        /**
         * 读取静态字段值
         * @param FieldIndex 静态字段索引
         * @return 字段值，未初始化的字段返回零值
         */
        FIrRuntimeValue GetFieldValue(int32_t FieldIndex);

        /**
         * 写入静态字段值
         * @param FieldIndex 静态字段索引
         * @param Value 要写入的值
         */
        void SetFieldValue(int32_t FieldIndex, const FIrRuntimeValue& Value);

        /**
         * 检查指定字段是否已初始化
         * @param FieldIndex 静态字段索引
         * @return true表示已初始化
         */
        bool IsFieldInitialized(int32_t FieldIndex) const;

        /**
         * 清空所有静态字段存储
         */
        void Clear();

    private:
        /**
         * 默认构造函数（单例模式，私有）
         */
        FIrStaticFieldStorage();

        /**
         * 析构函数
         */
        ~FIrStaticFieldStorage();

        /**
         * 禁止拷贝构造
         */
        FIrStaticFieldStorage(const FIrStaticFieldStorage&) = delete;

        /**
         * 禁止赋值
         */
        FIrStaticFieldStorage& operator=(const FIrStaticFieldStorage&) = delete;

        /** 静态字段值映射：字段索引 -> 字段值 */
        TMap<int32_t, FIrRuntimeValue> FieldValues_;

        /** 已初始化字段集合 */
        TSet<int32_t> InitializedFields_;

        /** 线程安全互斥锁 */
        mutable std::mutex Mutex_;
    };

} // namespace ir2cpp_runtime
