#include "ir2cpp_runtime/UnityInterop.h"

namespace ir2cpp_runtime
{

    /**
     * 获取单例实例
     * 使用局部静态变量保证线程安全的延迟初始化 
     */
    FUnityInterop& FUnityInterop::Get()
    {
        static FUnityInterop Instance;
        return Instance;
    }

    /** 注册 GetComponent 函数指针 */
    void FUnityInterop::RegisterGetComponent(FUnityGetComponentFunc Func)
    {
        GetComponentFunc_ = Func;
    }

    /** 注册 AddComponent 函数指针 */
    void FUnityInterop::RegisterAddComponent(FUnityAddComponentFunc Func)
    {
        AddComponentFunc_ = Func;
    }

    /** 注册 Instantiate 函数指针 */
    void FUnityInterop::RegisterInstantiate(FUnityInstantiateFunc Func)
    {
        InstantiateFunc_ = Func;
    }

    /** 注册 Destroy 函数指针 */
    void FUnityInterop::RegisterDestroy(FUnityDestroyFunc Func)
    {
        DestroyFunc_ = Func;
    }

    /** 注册 SendMessage 函数指针 */
    void FUnityInterop::RegisterSendMessage(FUnitySendMessageFunc Func)
    {
        SendMessageFunc_ = Func;
    }

    /** 注册 Spawn 函数指针 */
    void FUnityInterop::RegisterSpawn(FUnitySpawnFunc Func)
    {
        SpawnFunc_ = Func;
    }

    /**
     * 检查互操作是否已初始化
     * 当所有函数指针均已注册时返回 true 
     */
    bool FUnityInterop::IsInitialized() const
    {
        return GetComponentFunc_ != nullptr
            && AddComponentFunc_ != nullptr
            && InstantiateFunc_ != nullptr
            && DestroyFunc_ != nullptr
            && SendMessageFunc_ != nullptr
            && SpawnFunc_ != nullptr;
    }

    /**
     * 调用 Unity GetComponent 接口
     * 未注册函数指针时返回 nullptr，不崩溃 
     */
    FUnityNativeHandle FUnityInterop::GetComponent(FUnityNativeHandle GameObject, int32_t TypeIndex)
    {
        if (GetComponentFunc_ == nullptr)
        {
            return nullptr;
        }
        return GetComponentFunc_(GameObject, TypeIndex);
    }

    /**
     * 调用 Unity AddComponent 接口
     * 未注册函数指针时返回 nullptr，不崩溃 
     */
    FUnityNativeHandle FUnityInterop::AddComponent(FUnityNativeHandle GameObject, int32_t TypeIndex)
    {
        if (AddComponentFunc_ == nullptr)
        {
            return nullptr;
        }
        return AddComponentFunc_(GameObject, TypeIndex);
    }

    /**
     * 调用 Unity Instantiate 接口
     * 未注册函数指针时返回 nullptr，不崩溃 
     */
    FUnityNativeHandle FUnityInterop::Instantiate(FUnityNativeHandle Source, int32_t Count)
    {
        if (InstantiateFunc_ == nullptr)
        {
            return nullptr;
        }
        return InstantiateFunc_(Source, Count);
    }

    /**
     * 调用 Unity Destroy 接口
     * 未注册函数指针时直接返回，不崩溃 
     */
    void FUnityInterop::Destroy(FUnityNativeHandle Object, float Delay)
    {
        if (DestroyFunc_ == nullptr)
        {
            return;
        }
        DestroyFunc_(Object, Delay);
    }

    /**
     * 调用 Unity SendMessage 接口
     * 未注册函数指针时直接返回，不崩溃 
     */
    void FUnityInterop::SendMessage(FUnityNativeHandle GameObject, const char* MethodName, const char* Param)
    {
        if (SendMessageFunc_ == nullptr)
        {
            return;
        }
        SendMessageFunc_(GameObject, MethodName, Param);
    }

    /**
     * 调用 Unity Spawn 接口（实例化预制体）
     * 未注册函数指针时返回 nullptr，不崩溃 
     */
    FUnityNativeHandle FUnityInterop::Spawn(int32_t PrefabTypeIndex, int32_t Count)
    {
        if (SpawnFunc_ == nullptr)
        {
            return nullptr;
        }
        return SpawnFunc_(PrefabTypeIndex, Count);
    }

} // namespace ir2cpp_runtime
