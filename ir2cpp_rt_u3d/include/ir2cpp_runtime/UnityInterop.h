#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"

namespace ir2cpp_runtime
{
    /**
     * Unity 原生对象句柄类型
     * 对应 Unity C++ 层的 Object 指针
     */
    using FUnityNativeHandle = void*;

    /**
     * Unity 互操作函数指针类型定义
     * 这些函数指针由 Unity 引擎侧注册，运行时通过函数指针回调 Unity API
     */

    /** GetComponent 函数指针类型 */
    using FUnityGetComponentFunc = FUnityNativeHandle(*)(FUnityNativeHandle GameObject, int32_t TypeIndex);

    /** AddComponent 函数指针类型 */
    using FUnityAddComponentFunc = FUnityNativeHandle(*)(FUnityNativeHandle GameObject, int32_t TypeIndex);

    /** ObjectInstantiate 函数指针类型 */
    using FUnityInstantiateFunc = FUnityNativeHandle(*)(FUnityNativeHandle Source, int32_t Count);

    /** Destroy 函数指针类型 */
    using FUnityDestroyFunc = void(*)(FUnityNativeHandle Object, float Delay);

    /** SendMessage 函数指针类型 */
    using FUnitySendMessageFunc = void(*)(FUnityNativeHandle GameObject, const char* MethodName, const char* Param);

    /** Spawn 函数指针类型（实例化预制体） */
    using FUnitySpawnFunc = FUnityNativeHandle(*)(int32_t PrefabTypeIndex, int32_t Count);

    /**
     * Unity 互操作桥接器
     * 管理 Unity 原生函数指针的注册和调用
     * 在 Unity 编辑器或运行时启动时，通过注册函数指针将 Unity API 暴露给 ir2cpp 运行时
     */
    class FUnityInterop
    {
    public:
        /** 获取单例实例 */
        static FUnityInterop& Get();

        /**
         * 注册 Unity 互操作函数指针
         * 由 Unity 引擎侧在初始化时调用
         */
        void RegisterGetComponent(FUnityGetComponentFunc Func);
        void RegisterAddComponent(FUnityAddComponentFunc Func);
        void RegisterInstantiate(FUnityInstantiateFunc Func);
        void RegisterDestroy(FUnityDestroyFunc Func);
        void RegisterSendMessage(FUnitySendMessageFunc Func);
        void RegisterSpawn(FUnitySpawnFunc Func);

        /** 检查互操作是否已初始化 */
        bool IsInitialized() const;

        /** 互操作调用接口 */
        FUnityNativeHandle GetComponent(FUnityNativeHandle GameObject, int32_t TypeIndex);
        FUnityNativeHandle AddComponent(FUnityNativeHandle GameObject, int32_t TypeIndex);
        FUnityNativeHandle Instantiate(FUnityNativeHandle Source, int32_t Count = 1);
        void Destroy(FUnityNativeHandle Object, float Delay = 0.0f);
        void SendMessage(FUnityNativeHandle GameObject, const char* MethodName, const char* Param = "");
        FUnityNativeHandle Spawn(int32_t PrefabTypeIndex, int32_t Count = 1);

    private:
        FUnityInterop() = default;

        FUnityGetComponentFunc GetComponentFunc_ = nullptr;
        FUnityAddComponentFunc AddComponentFunc_ = nullptr;
        FUnityInstantiateFunc InstantiateFunc_ = nullptr;
        FUnityDestroyFunc DestroyFunc_ = nullptr;
        FUnitySendMessageFunc SendMessageFunc_ = nullptr;
        FUnitySpawnFunc SpawnFunc_ = nullptr;
    };

} // namespace ir2cpp_runtime
