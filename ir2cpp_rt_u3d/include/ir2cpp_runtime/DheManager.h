#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "DllFormat.h"
#include <mutex>
#include <chrono>

namespace ir2cpp_runtime
{

    /** FIrRuntimeDllData 前向声明（避免循环包含） */
    struct FIrRuntimeDllData;

    /** FIrVTablePatcher 前向声明 */
    class FIrVTablePatcher;

    /**
     * DHE方法替换条目
     * 记录AOT方法被替换为IR方法时的映射关系及所属模块，
     * 用于卸载时按模块精确清理替换记录
     */
    struct FIrDheReplacementEntry
    {
        int32_t IrMethodIndex;  /**< 替换后的IR方法索引 */
        FString ModuleName;     /**< 所属热更新模块名称 */

        /** 默认构造函数 */
        FIrDheReplacementEntry()
            : IrMethodIndex(INDEX_NONE)
        {
        }

        /**
         * 带参数构造函数
         * @param InIrMethodIndex IR方法索引
         * @param InModuleName 所属模块名称
         */
        FIrDheReplacementEntry(int32_t InIrMethodIndex, const FString& InModuleName)
            : IrMethodIndex(InIrMethodIndex)
            , ModuleName(InModuleName)
        {
        }
    };

    /**
     * DHE虚表修补记录
     * 记录DHE替换虚方法时修补的Il2CppClass和Slot信息，
     * 用于卸载时恢复原始虚表
     */
    struct FDheVTablePatchInfo
    {
        void* ClassPtr;          /**< Il2CppClass指针 */
        int32_t Slot;            /**< 虚方法槽位索引 */
        int32_t AotMethodIndex;  /**< AOT方法索引 */
        FString ModuleName;      /**< 所属热更新模块名称 */
        TArray<int32_t> PatchedInterfaceIndices; /**< 已修补的接口类型索引列表，用于卸载时恢复接口映射 */

        /** 默认构造函数 */
        FDheVTablePatchInfo()
            : ClassPtr(nullptr)
            , Slot(-1)
            , AotMethodIndex(INDEX_NONE)
        {
        }
    };

    /**
     * 差分混合执行（DHE）模块信息结构
     * 记录已加载的热更新模块的元数据，
     * 包括模块名、版本、方法数量等
     */
    struct FIrDheModuleInfo
    {
        FString ModuleName;             /**< 模块名称 */
        FString Version;                /**< 模块版本号 */
        int32_t MethodCount;            /**< 模块中的方法数量 */
        int32_t TypeCount;              /**< 模块中的类型数量 */
        int32_t FieldCount;             /**< 模块中的字段数量 */
        int32_t ReplacedMethodCount;    /**< 被替换的AOT方法数量 */
        int32_t AddedMethodCount;       /**< 新增的方法数量 */
        uint64_t AotSignatureHash;      /**< 模块编译时的AOT签名哈希 */
        int64_t LoadTimestamp;          /**< 加载时间戳（毫秒） */

        /**
         * 默认构造函数
         */
        FIrDheModuleInfo()
            : MethodCount(0)
            , TypeCount(0)
            , FieldCount(0)
            , ReplacedMethodCount(0)
            , AddedMethodCount(0)
            , AotSignatureHash(0)
            , LoadTimestamp(0)
        {
        }
    };

    /**
     * 差分混合执行（DHE）管理器
     * 核心热更新引擎，管理AOT方法替换和新增方法，
     * 实现类似HybridCLR的热更新机制：
     * - AOT方法可被IR解释执行的热更新版本替换
     * - 新方法可添加到已有类型中
     * - 版本校验确保AOT与热更新代码的兼容性
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrDheManager
    {
    public:
        /**
         * 初始化DHE管理器
         * @return true表示初始化成功
         */
        bool Initialize();

        /**
         * 关闭DHE管理器，卸载所有热更新模块
         */
        void Shutdown();

        /**
         * 从文件加载热更新DLL
         * 反序列化.ir.dll，注册类型/方法/字段，应用方法替换
         * @param DllPath DLL文件路径
         * @return true表示加载成功
         */
        bool LoadHotUpdateDll(const FString& DllPath);

        /**
         * 从内存加载热更新DLL
         * @param DllData DLL二进制数据
         * @return true表示加载成功
         */
        bool LoadHotUpdateDllFromMemory(const TArray<uint8_t>& DllData);

        /**
         * 卸载热更新模块
         * 恢复被替换的AOT方法，移除新增方法
         * @param ModuleName 模块名称
         * @return true表示卸载成功
         */
        bool UnloadHotUpdateDll(const FString& ModuleName);

        /**
         * 替换AOT方法为IR解释执行版本
         * 更新方法注册表，将AOT调用重定向到IR解释器
         * @param AotMethodIndex AOT方法索引
         * @param IrMethodIndex IR方法索引
         * @param ModuleName 所属热更新模块名称
         * @return true表示替换成功
         */
        bool ReplaceMethod(int32_t AotMethodIndex, int32_t IrMethodIndex, const FString& ModuleName);

        /**
         * 恢复被替换的AOT方法
         * 从替换映射中移除记录，并恢复CallDispatcher的原始AOT方法路由
         * @param AotMethodIndex AOT方法索引
         * @return true表示恢复成功，false表示该方法未被替换
         */
        bool RestoreMethod(int32_t AotMethodIndex);

        /**
         * 向已有类型添加新方法
         * 扩展类型的方法列表，注册新方法到方法注册表
         * @param TypeIndex 类型索引
         * @param IrMethodIndex IR方法索引
         * @param ModuleName 所属热更新模块名称
         * @return true表示添加成功
         */
        bool AddMethod(int32_t TypeIndex, int32_t IrMethodIndex, const FString& ModuleName);

        /**
         * 检查AOT方法是否已被替换
         * @param MethodIndex 方法索引
         * @return true表示已被替换
         */
        bool IsMethodReplaced(int32_t MethodIndex);

        /**
         * 检查方法是否为热更新新增
         * @param MethodIndex 方法索引
         * @return true表示为新增方法
         */
        bool IsMethodAdded(int32_t MethodIndex);

        /**
         * 获取替换AOT方法的IR方法索引
         * @param AotMethodIndex AOT方法索引
         * @return IR方法索引，未替换返回INDEX_NONE
         */
        int32_t GetReplacementMethod(int32_t AotMethodIndex);

        /**
         * 检查热更新DLL与当前AOT构建的兼容性
         * 比较DLL头中的AotSignatureHash与运行时AOT哈希
         * @param DllPath DLL文件路径
         * @return true表示兼容
         */
        bool CheckVersion(const FString& DllPath);

        /**
         * 获取当前AOT签名哈希
         * @return AOT签名哈希值
         */
        uint64_t GetAotSignatureHash();

        /**
         * 设置当前AOT签名哈希
         * @param Hash AOT签名哈希值
         */
        void SetAotSignatureHash(uint64_t Hash);

        /**
         * 获取已加载的热更新模块数量
         * @return 模块数量
         */
        int32_t GetLoadedModuleCount() const;

        /**
         * 获取已加载的热更新模块信息
         * @param ModuleName 模块名称
         * @return 模块信息指针，未找到返回nullptr
         */
        const FIrDheModuleInfo* GetModuleInfo(const FString& ModuleName);

        /**
         * 设置VTablePatcher实例指针
         * DHE替换虚方法时需要同步修补Il2CppClass虚表
         * @param Patcher VTablePatcher指针（非拥有，由IrRuntime管理生命周期）
         */
        void SetVTablePatcher(FIrVTablePatcher* Patcher);

        /**
         * 获取VTablePatcher实例指针
         * @return VTablePatcher指针，未设置返回nullptr
         */
        FIrVTablePatcher* GetVTablePatcher() const;

    private:
        /**
         * 内部加载热更新DLL的通用实现
         * @param DllData DLL二进制数据
         * @param ModuleName 模块名称（用于注册）
         * @return true表示加载成功
         */
        bool LoadHotUpdateDllInternal(const TArray<uint8_t>& DllData, const FString& ModuleName);

        /**
         * 应用DHE方法替换和新增
         * 遍历方法定义，对标记为bIsDheReplaced的方法调用ReplaceMethod，
         * 对标记为bIsDheAdded的方法调用AddMethod
         * @param DllData 反序列化后的DLL数据
         * @param ModuleInfo 模块信息（用于统计）
         */
        void ApplyDhePatches(const FIrRuntimeDllData& DllData, FIrDheModuleInfo& ModuleInfo);

        /**
         * 替换AOT方法为IR解释执行版本（内部无锁版本）
         * 由ReplaceMethod（加锁）和ApplyDhePatches（已持有锁）调用
         * @param AotMethodIndex AOT方法索引
         * @param IrMethodIndex IR方法索引
         * @param ModuleName 所属热更新模块名称
         * @return true表示替换成功
         */
        bool ReplaceMethodInternal(int32_t AotMethodIndex, int32_t IrMethodIndex, const FString& ModuleName);

        /**
         * 向已有类型添加新方法（内部无锁版本）
         * 由AddMethod（加锁）和ApplyDhePatches（已持有锁）调用
         * @param TypeIndex 类型索引
         * @param IrMethodIndex IR方法索引
         * @param ModuleName 所属热更新模块名称
         * @return true表示添加成功
         */
        bool AddMethodInternal(int32_t TypeIndex, int32_t IrMethodIndex, const FString& ModuleName);

        /** AOT方法替换映射（AOT方法索引 -> 替换条目，含IR方法索引和模块名） */
        TMap<int32_t, FIrDheReplacementEntry> ReplacementMap_;

        /** 热更新新增方法映射（方法索引 -> 所属模块名称） */
        TMap<int32_t, FString> AddedMethods_;

        /** 已加载的热更新模块信息映射（模块名 -> 模块信息） */
        TMap<FString, FIrDheModuleInfo> LoadedModules_;

        /** 当前AOT签名哈希 */
        uint64_t AotSignatureHash_ = 0;

        /** VTablePatcher实例指针（非拥有，由IrRuntime管理生命周期） */
        FIrVTablePatcher* VTablePatcher_ = nullptr;

        /** DHE虚表修补记录映射（AOT方法索引 -> 修补信息） */
        TMap<int32_t, FDheVTablePatchInfo> DheVTablePatchMap_;

        /** 线程安全互斥锁 */
        mutable std::mutex Mutex_;

        /** 是否已初始化 */
        bool bInitialized_ = false;
    };

} // namespace ir2cpp_runtime
