#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "IrMethod.h"
#include "DllFormat.h"
#include <mutex>

namespace ir2cpp_runtime
{

    /**
     * 运行时方法信息结构
     * 存储方法的运行时元数据，用于方法查找、调用和解释执行
     * 版本 3 新增：
     *   - bIsVarArg 标志（通过 Flags 位域）标记变参方法
     *   - ReturnTypeSize 返回类型大小，用于 struct 返回值缓冲区分配
     */
    struct FIrRuntimeMethodInfo
    {
        FString Name;                    /**< 方法名称 */
        int32_t MethodDefIndex;          /**< 对应的方法定义索引 */
        int32_t DeclaringTypeIndex;      /**< 声明类型索引 */
        int32_t ReturnTypeIndex;         /**< 返回类型索引 */
        TArray<int32_t> ParameterTypeIndices; /**< 参数类型索引列表 */
        int32_t ParamCount;              /**< 参数数量 */
        int32_t IrCodeOffset;            /**< IR代码在IrCodeData中的偏移（-1表示AOT方法） */
        int32_t IrCodeSize;              /**< IR代码大小（字节数） */
        int32_t LocalCount;              /**< 局部变量数 */
        int32_t RegCount;                /**< 虚拟寄存器数 */
        int16_t Slot;                    /**< 虚表槽位（-1表示非虚方法） */
        FIrRuntimeMethodFlags Flags;     /**< 运行时方法标志 */
        int32_t ExHandlerStartIndex;     /**< 异常处理器起始索引 */
        int32_t ExHandlerCount;          /**< 异常处理器数量 */
        // 版本 3 新增：返回类型大小（字节），0 表示无返回值或非 struct 返回值，>0 表示 struct 返回值大小
        int32_t ReturnTypeSize;          /**< 返回类型大小 */

        /**
         * 默认构造函数
         */
        FIrRuntimeMethodInfo()
            : MethodDefIndex(INDEX_NONE)
            , DeclaringTypeIndex(INDEX_NONE)
            , ReturnTypeIndex(INDEX_NONE)
            , ParamCount(0)
            , IrCodeOffset(INDEX_NONE)
            , IrCodeSize(0)
            , LocalCount(0)
            , RegCount(0)
            , Slot(-1)
            , ExHandlerStartIndex(INDEX_NONE)
            , ExHandlerCount(0)
            , ReturnTypeSize(0)
        {
            std::memset(&Flags, 0, sizeof(Flags));
        }
    };

    /**
     * 方法注册表
     * 管理所有已加载方法的运行时信息，支持按名称和索引查找
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrMethodRegistry
    {
    public:
        /**
         * 注册一个方法到注册表
         * @param MethodInfo 运行时方法信息
         * @return 分配的方法索引，-1表示注册失败
         */
        int32_t RegisterMethod(const FIrRuntimeMethodInfo& MethodInfo);

        /**
         * 从注册表注销一个方法
         * @param Index 方法索引
         * @return true表示注销成功
         */
        bool UnregisterMethod(int32_t Index);

        /**
         * 通过方法全限定名查找方法
         * 全限定名格式为 "Namespace.TypeName::MethodName"
         * @param FullName 方法全限定名
         * @return 方法索引，未找到返回-1
         */
        int32_t FindByName(const FString& FullName) const;

        /**
         * 通过方法索引查找方法
         * @param Index 方法索引
         * @return 方法索引（验证有效性），无效返回-1
         */
        int32_t FindByIndex(int32_t Index) const;

        /**
         * 获取方法的IR代码体
         * @param Index 方法索引
         * @param IrCodeData IR代码原始数据
         * @param OutOffset 输出代码偏移
         * @param OutSize 输出代码大小
         * @return true表示获取成功
         */
        bool GetMethodBody(int32_t Index, const TArray<uint8_t>& IrCodeData,
            int32_t& OutOffset, int32_t& OutSize) const;

        /**
         * 获取运行时方法信息
         * @param Index 方法索引
         * @return 运行时方法信息指针，索引无效时返回nullptr
         */
        FIrRuntimeMethodInfo* GetRuntimeMethod(int32_t Index);

        /**
         * 获取运行时方法信息（const版本）
         * @param Index 方法索引
         * @return 运行时方法信息指针，索引无效时返回nullptr
         */
        const FIrRuntimeMethodInfo* GetRuntimeMethod(int32_t Index) const;

        /**
         * 获取已注册方法数量
         * @return 方法数量
         */
        int32_t GetMethodCount() const;

        /**
         * 清空所有已注册的方法
         */
        void Clear();

    private:
        TArray<FIrRuntimeMethodInfo> Methods_;            /**< 方法信息数组 */
        TMap<FString, int32_t> NameToIndexMap_;           /**< 全限定名到索引的映射 */
        mutable std::mutex Mutex_;                         /**< 线程安全互斥锁 */
    };

} // namespace ir2cpp_runtime
