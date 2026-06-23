#pragma once

#include "IrPlatform.h"
#include <mutex>
#include <chrono>

namespace ir2cpp_runtime
{

    /**
     * 已加载模块信息结构
     * 保存已加载的.ir.dll模块的数据和元信息
     */
    struct FIrLoadedModule
    {
        FString ModuleName;             /**< 模块名称 */
        TArray<uint8_t> Data;           /**< 模块二进制数据 */
        int64_t LoadTimestamp;          /**< 加载时间戳（毫秒） */
        int32_t DataSize;               /**< 数据大小（字节） */

        /**
         * 默认构造函数
         */
        FIrLoadedModule()
            : LoadTimestamp(0)
            , DataSize(0)
        {
        }
    };

    /**
     * DLL加载器
     * 负责从磁盘或内存加载.ir.dll文件，
     * 管理已加载模块的生命周期
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrDllLoader
    {
    public:
        /**
         * 从文件加载DLL
         * @param Path DLL文件路径
         * @return true表示加载成功
         */
        bool LoadFromFile(const FString& Path);

        /**
         * 从内存加载DLL
         * @param Data DLL二进制数据
         * @return true表示加载成功
         */
        bool LoadFromMemory(const TArray<uint8_t>& Data);

        /**
         * 检查模块是否已加载
         * @param ModuleName 模块名称
         * @return true表示已加载
         */
        bool IsLoaded(const FString& ModuleName);

        /**
         * 获取已加载的模块数据
         * @param ModuleName 模块名称
         * @return 模块信息指针，未找到返回nullptr
         */
        FIrLoadedModule* GetLoadedModule(const FString& ModuleName);

        /**
         * 获取已加载的模块数据（const版本）
         * @param ModuleName 模块名称
         * @return 模块信息指针，未找到返回nullptr
         */
        const FIrLoadedModule* GetLoadedModule(const FString& ModuleName) const;

        /**
         * 卸载模块
         * @param ModuleName 模块名称
         * @return true表示卸载成功
         */
        bool UnloadModule(const FString& ModuleName);

    private:
        /**
         * 从文件路径提取模块名
         * 使用文件名（不含扩展名）作为模块名
         * @param Path 文件路径
         * @return 模块名称
         */
        static FString ExtractModuleName(const FString& Path);

        /** 已加载模块映射（模块名 -> 模块信息） */
        TMap<FString, FIrLoadedModule> LoadedModules_;

        /** 线程安全互斥锁 */
        mutable std::mutex Mutex_;
    };

} // namespace ir2cpp_runtime
