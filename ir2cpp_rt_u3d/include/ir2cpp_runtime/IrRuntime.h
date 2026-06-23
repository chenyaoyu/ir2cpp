#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "TypeRegistry.h"
#include "MethodRegistry.h"
#include "FieldRegistry.h"
#include "Interpreter.h"
#include "CallDispatcher.h"
#include "AotBridge.h"
#include "DheManager.h"
#include "VTablePatcher.h"
#include "GCIntegration.h"
#include "ObjectAllocator.h"
#include "DllLoader.h"
#include "MetadataLoader.h"

namespace ir2cpp_runtime
{

    /**
     * ir2cpp 运行时主入口
     * 整合解释器、元数据加载器、注册表、AOT桥接、DHE管理器、GC集成等所有运行时组件
     */
    class FIrRuntime
    {
    public:
        FIrRuntime();
        ~FIrRuntime();

        /** 运行时配置 */
        struct FRuntimeConfig
        {
            int32_t MaxCallStackDepth;    // 最大调用栈深度（默认 256）
            int32_t MaxObjectSize;        // 最大对象大小（默认 64MB）
            bool bEnableGcIntegration;    // 是否启用 GC 集成 
            bool bEnableDhe;             // 是否启用差分混合执行 
            bool bVerbose;               // 是否输出详细日志 

            /** 默认构造函数 */
            FRuntimeConfig()
                : MaxCallStackDepth(256)
                , MaxObjectSize(64 * 1024 * 1024)
                , bEnableGcIntegration(true)
                , bEnableDhe(false)
                , bVerbose(false)
            {
            }
        };

        /** 初始化运行时 */
        bool Initialize(const FRuntimeConfig& Config);

        /** 关闭运行时 */
        void Shutdown();

        /** 加载热更新 DLL */
        bool LoadHotUpdateDll(const FString& DllPath);

        /** 从内存加载热更新 DLL */
        bool LoadHotUpdateDllFromMemory(const TArray<uint8_t>& DllData);

        /** 卸载热更新模块 */
        bool UnloadHotUpdateDll(const FString& ModuleName);

        /** 调用 IR 方法 */
        bool CallMethod(int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /** 调用虚方法 */
        bool CallVirtualMethod(void* ObjectPtr, int32_t Slot, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /** 注册 AOT 方法 */
        void RegisterAotMethod(const FString& MethodName, const FString& TypeName, const FString& Namespace, void* FunctionPtr);

        /** 通过 Token 注册 AOT 方法 */
        void RegisterAotMethodByToken(uint32_t Token, void* FunctionPtr);

        /** 获取类型注册表 */
        FIrTypeRegistry& GetTypeRegistry();
        const FIrTypeRegistry& GetTypeRegistry() const;

        /** 获取方法注册表 */
        FIrMethodRegistry& GetMethodRegistry();
        const FIrMethodRegistry& GetMethodRegistry() const;

        /** 获取字段注册表 */
        FIrFieldRegistry& GetFieldRegistry();
        const FIrFieldRegistry& GetFieldRegistry() const;

        /** 获取解释器 */
        FIrInterpreter& GetInterpreter();
        const FIrInterpreter& GetInterpreter() const;

        /** 获取 AOT 桥接器 */
        FIrAotBridge& GetAotBridge();
        const FIrAotBridge& GetAotBridge() const;

        /** 获取 DHE 管理器 */
        FIrDheManager& GetDheManager();
        const FIrDheManager& GetDheManager() const;

        /** 获取 VTable 修补器 */
        FIrVTablePatcher& GetVTablePatcher();
        const FIrVTablePatcher& GetVTablePatcher() const;

        /** 获取 GC 集成 */
        FIrGCIntegration& GetGCIntegration();
        const FIrGCIntegration& GetGCIntegration() const;

        /** 获取对象分配器 */
        FIrObjectAllocator& GetObjectAllocator();
        const FIrObjectAllocator& GetObjectAllocator() const;

        /** 检查运行时是否已初始化 */
        bool IsInitialized() const;

        /** 获取已加载模块数量 */
        int32_t GetLoadedModuleCount() const;

    private:
        bool bInitialized_;
        FRuntimeConfig Config_;

        // 核心组件（自有） 
        FIrTypeRegistry TypeRegistry_;
        FIrMethodRegistry MethodRegistry_;
        FIrFieldRegistry FieldRegistry_;
        FIrInterpreter Interpreter_;
        FIrCallDispatcher CallDispatcher_;
        FIrAotBridge AotBridge_;
        FIrDheManager DheManager_;
        FIrVTablePatcher VTablePatcher_;
        FIrGCIntegration& GCIntegration_;
        FIrObjectAllocator& ObjectAllocator_;
        FIrDllLoader DllLoader_;
        FIrMetadataLoader MetadataLoader_;
    };

} // namespace ir2cpp_runtime
