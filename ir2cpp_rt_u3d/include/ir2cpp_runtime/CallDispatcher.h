#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "IrMethod.h"
#include "Interpreter.h"

#include <shared_mutex>
#include <mutex>

namespace ir2cpp_runtime
{

    /**
     * AOT 原生函数指针类型
     * 签名：int32_t (*)(FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
     */
    using FIrAotFunctionPtr = int32_t(*)(FIrRuntimeValue*, int32_t, FIrRuntimeValue&);

    /**
     * 虚表条目
     * 存储虚表中每个槽位的方法索引和函数指针
     */
    struct FIrVTableEntry
    {
        int32_t MethodIndex;         // 方法定义索引
        FIrAotFunctionPtr FuncPtr;   // AOT函数指针（IR方法为nullptr）
    };

    /**
     * 接口映射条目
     * 存储接口方法到实现方法的映射关系
     */
    struct FIrInterfaceMapEntry
    {
        int32_t InterfaceTypeIndex;  // 接口类型索引
        int32_t InterfaceMethodIndex;// 接口方法索引
        int32_t ImplMethodIndex;     // 实现方法索引
        FIrAotFunctionPtr FuncPtr;   // AOT函数指针（IR方法为nullptr）
    };

    /**
     * DHE替换方法轻量信息
     * 仅存储DispatchCall所需的最小字段，避免悬垂指针风险
     */
    struct FIrDheReplacementInfo
    {
        int32_t MethodDefIndex;  // 替换后的IR方法定义索引
        bool bIsAot;             // 是否AOT方法（DHE替换通常为false）
    };

    /**
     * IR 调用分发器
     * 负责方法调用的分发逻辑，包括：
     * - IR方法：创建新栈帧，委托给解释器执行
     * - AOT方法：查找原生函数指针，直接调用
     * - 虚方法调用：通过虚表解析
     * - 接口方法调用：通过接口映射解析
     */
    class FIrCallDispatcher
    {
    public:
        /**
         * 分发方法调用
         * @param MethodIndex 方法定义索引
         * @param Args 参数数组
         * @param ArgCount 参数数量
         * @param OutResult 输出返回值
         * @return 0表示正常返回，非0表示异常退出
         */
        static int32_t DispatchCall(int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /**
         * 分发泛型方法实例化调用
         * 通过泛型方法缓存查找或创建实例化方法，再委托执行
         * @param OriginalMethodIndex 原始泛型方法定义索引
         * @param bIsMemberRef 原始方法索引是否为MemberRef（true=MemberRef，false=MethodDef）
         * @param TypeArgs 类型参数索引数组指针
         * @param TypeArgCount 类型参数数量
         * @param Args 参数数组
         * @param ArgCount 参数数量
         * @param OutResult 输出返回值
         * @return 0表示正常返回，非0表示异常退出
         */
        static int32_t DispatchGenericCall(int32_t OriginalMethodIndex,
            bool bIsMemberRef,
            const int32_t* TypeArgs, int32_t TypeArgCount,
            FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /**
         * 分发虚方法调用
         * @param TypeIndex 类型索引（用于虚表查找）
         * @param Slot 虚表槽位
         * @param Args 参数数组（Args[0]为this指针）
         * @param ArgCount 参数数量
         * @param OutResult 输出返回值
         * @return 0表示正常返回，非0表示异常退出
         */
        static int32_t DispatchVirtualCall(int32_t TypeIndex, int32_t Slot, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /**
         * 分发接口方法调用
         * @param TypeIndex 类型索引
         * @param MethodIndex 接口方法索引
         * @param Args 参数数组（Args[0]为this指针）
         * @param ArgCount 参数数量
         * @param OutResult 输出返回值
         * @return 0表示正常返回，非0表示异常退出
         */
        static int32_t DispatchInterfaceCall(int32_t TypeIndex, int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /**
         * 注册AOT原生函数指针
         * @param MethodIndex 方法定义索引
         * @param FuncPtr 原生函数指针
         */
        static void RegisterAotFunction(int32_t MethodIndex, FIrAotFunctionPtr FuncPtr);

        /**
         * 检查方法是否为AOT方法（无IR体）
         * @param MethodIndex 方法定义索引
         * @return true表示为AOT方法
         */
        static bool IsAotMethod(int32_t MethodIndex);

        /**
         * 注册虚表
         * @param TypeIndex 类型索引
         * @param Entries 虚表条目数组
         * @param EntryCount 条目数量
         */
        static void RegisterVTable(int32_t TypeIndex, const FIrVTableEntry* Entries, int32_t EntryCount);

        /**
         * 注册接口映射
         * @param TypeIndex 实现类型索引
         * @param Entries 接口映射条目数组
         * @param EntryCount 条目数量
         */
        static void RegisterInterfaceMap(int32_t TypeIndex, const FIrInterfaceMapEntry* Entries, int32_t EntryCount);

        /**
         * 设置解释器实例引用
         * @param Interpreter 解释器指针
         */
        static void SetInterpreter(class FIrInterpreter* Interpreter);

        /**
         * 获取解释器实例引用
         * @return 解释器指针，未设置时返回nullptr
         */
        static class FIrInterpreter* GetInterpreter();

        /**
         * 获取AOT函数指针
         * @param MethodIndex 方法定义索引
         * @return AOT函数指针（未注册返回nullptr）
         */
        static FIrAotFunctionPtr GetAotFunction(int32_t MethodIndex);

        /**
         * 清空所有注册数据（AOT函数、虚表、接口映射）
         * 用于运行时关闭时释放资源
         */
        static void Clear();

        /**
         * 注册DHE替换方法条目
         * 当AOT方法被DHE热更新替换为IR方法时，将替换条目注册到CallDispatcher，
         * 使DispatchCall优先路由到替换后的IR方法
         * @param MethodDefIndex 被替换的AOT方法定义索引
         * @param IrMethodDefIndex 替换后的IR方法定义索引
         * @param bIsAot 替换方法是否为AOT方法（DHE替换通常为false）
         */
        static void RegisterDheReplacement(int32_t MethodDefIndex, int32_t IrMethodDefIndex, bool bIsAot);

        /**
         * 注销DHE替换方法条目
         * 当热更新模块卸载或方法恢复时，移除CallDispatcher中的DHE替换记录，
         * 使DispatchCall恢复到原始的AOT方法路由
         * @param MethodDefIndex 被替换的AOT方法定义索引
         */
        static void UnregisterDheReplacement(int32_t MethodDefIndex);

        /**
         * 注册 Delegate.Combine 静态方法索引
         * 在DLL加载时扫描方法元数据，将 System.Delegate/System.MulticastDelegate 上
         * 名为 Combine 的方法索引注册到此集合，供 IrpCall 处理器在分发前拦截 
         * @param MethodIdx Delegate.Combine 方法定义索引
         */
        static void RegisterDelegateCombine(int32_t MethodIdx);

        /**
         * 注册 Delegate.Remove 静态方法索引
         * 在DLL加载时扫描方法元数据，将 System.Delegate/System.MulticastDelegate 上
         * 名为 Remove 的方法索引注册到此集合，供 IrpCall 处理器在分发前拦截 
         * @param MethodIdx Delegate.Remove 方法定义索引
         */
        static void RegisterDelegateRemove(int32_t MethodIdx);

        /**
         * 检查方法索引是否为 Delegate.Combine
         * @param MethodIdx 方法定义索引
         * @return true 表示该方法为 Delegate.Combine
         */
        static bool IsDelegateCombine(int32_t MethodIdx);

        /**
         * 检查方法索引是否为 Delegate.Remove
         * @param MethodIdx 方法定义索引
         * @return true 表示该方法为 Delegate.Remove
         */
        static bool IsDelegateRemove(int32_t MethodIdx);

    private:
        /**
         * 从对象的运行时类型解析虚方法调用
         * 注意：调用者必须持有 Mutex_ 的共享锁，本函数在虚表查找完成后会释放锁，避免持锁期间执行方法 
         * @param Lock 调用者持有的共享锁引用，本函数在查找完成后释放该锁 
         * @param ObjPtr 对象指针
         * @param Slot 虚表槽位
         * @param Args 参数数组
         * @param ArgCount 参数数量
         * @param OutResult 输出返回值
         * @return 0表示正常返回，非0表示异常退出
         */
        static int32_t ResolveAndCallVirtual(std::shared_lock<std::shared_mutex>& Lock, void* ObjPtr, int32_t Slot, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /**
         * 从对象的运行时类型解析接口方法调用
         * 注意：调用者必须持有 Mutex_ 的共享锁，本函数在接口映射查找完成后会释放锁，避免持锁期间执行方法 
         * @param Lock 调用者持有的共享锁引用，本函数在查找完成后释放该锁 
         * @param ObjPtr 对象指针
         * @param TypeIndex 接口类型索引
         * @param MethodIndex 接口方法索引
         * @param Args 参数数组
         * @param ArgCount 参数数量
         * @param OutResult 输出返回值
         * @return 0表示正常返回，非0表示异常退出
         */
        static int32_t ResolveAndCallInterface(std::shared_lock<std::shared_mutex>& Lock, void* ObjPtr, int32_t TypeIndex, int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /** AOT函数注册表 */
        static TMap<int32_t, FIrAotFunctionPtr> AotFunctions_;

        /** DHE替换方法注册表（AOT方法索引 -> 替换的轻量信息），优先于AotFunctions_查找 */
        static TMap<int32_t, FIrDheReplacementInfo> DheReplacements_;

        /** 虚表注册表（类型索引 -> 虚表条目数组） */
        static TMap<int32_t, TArray<FIrVTableEntry>> VTables_;

        /** 接口映射注册表（实现类型索引 -> 接口映射条目数组） */
        static TMap<int32_t, TArray<FIrInterfaceMapEntry>> InterfaceMaps_;

        /** 解释器实例引用 */
        static FIrInterpreter* Interpreter_;

        /** Delegate.Combine 方法定义索引集合，IrpCall 分发前拦截以构建多播委托链 */
        static TSet<int32_t> DelegateCombineIndices_;

        /** Delegate.Remove 方法定义索引集合，IrpCall 分发前拦截以拆解多播委托链 */
        static TSet<int32_t> DelegateRemoveIndices_;

        /** 读写锁，保护所有静态数据成员的并发访问（DLL加载/卸载与方法调用并发时避免数据竞争） */
        static std::shared_mutex Mutex_;
    };

} // namespace ir2cpp_runtime
