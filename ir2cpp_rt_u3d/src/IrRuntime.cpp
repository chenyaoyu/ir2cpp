#include "ir2cpp_runtime/IrRuntime.h"
#include "ir2cpp_runtime/VersionChecker.h"
#include "ir2cpp_runtime/IrDeserializer.h"
#include "ir2cpp_runtime/WriteBarrier.h"
#include "ir2cpp_runtime/IrStackType.h"

#include <iostream>

namespace ir2cpp_runtime
{

    /**
     * 根据类型索引解析栈类型
     * 通过查找类型注册表中的类型信息，推断该类型在解释器栈上的表示类型
     * @param TypeIndex 类型定义索引
     * @param TypeRegistry 类型注册表引用
     * @return 对应的栈类型枚举值，无法解析时默认返回 Obj
     */
    static EIrpStackType ResolveStackTypeFromTypeIndex(int32_t TypeIndex, const FIrTypeRegistry& TypeRegistry)
    {
        if (TypeIndex < 0)
        {
            return EIrpStackType::I4;
        }

        const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry.GetRuntimeType(TypeIndex);
        if (!TypeInfo)
        {
            return EIrpStackType::Obj;
        }

        // 值类型判断
        if (TypeInfo->Flags.bIsValueType)
        {
            // 枚举底层为 I4
            if (TypeInfo->Flags.bIsEnum)
            {
                return EIrpStackType::I4;
            }
            // 其他值类型
            return EIrpStackType::ValueType;
        }

        // 通过类型全限定名推断栈类型
        FString FullName = TypeInfo->Namespace.empty()
            ? TypeInfo->Name
            : TypeInfo->Namespace + "." + TypeInfo->Name;
        return CsTypeToStackType(FullName);
    }

    /**
     * 根据类型定义索引解析栈类型信息（版本 3 新增）
     * 携带 TypeDefIndex 用于 struct 参数 ABI 分类和 HFA 识别
     * @param TypeIndex 类型定义索引
     * @param TypeRegistry 类型注册表引用
     * @return 对应的栈类型信息结构体，包含 Type/Size/bIsUnsigned/TypeDefIndex
     */
    static FIrpStackTypeInfo ResolveStackTypeInfoFromTypeIndex(int32_t TypeIndex, const FIrTypeRegistry& TypeRegistry)
    {
        FIrpStackTypeInfo Info;
        Info.Type = EIrpStackType::I4;
        Info.Size = 4;
        Info.bIsUnsigned = false;
        Info.TypeDefIndex = -1;

        if (TypeIndex < 0)
        {
            return Info;
        }

        const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry.GetRuntimeType(TypeIndex);
        if (!TypeInfo)
        {
            Info.Type = EIrpStackType::Obj;
            Info.Size = sizeof(void*);
            // 类型未注册，TypeDefIndex 设为 -1 避免跳板越界访问
            Info.TypeDefIndex = -1;
            return Info;
        }

        // 值类型判断
        if (TypeInfo->Flags.bIsValueType)
        {
            // 枚举底层为 I4
            if (TypeInfo->Flags.bIsEnum)
            {
                Info.Type = EIrpStackType::I4;
                Info.Size = 4;
                Info.TypeDefIndex = TypeIndex;
                return Info;
            }
            // 其他值类型，携带 TypeDefIndex 用于 ABI 分类
            Info.Type = EIrpStackType::ValueType;
            Info.Size = static_cast<uint8_t>(TypeInfo->InstanceSize);
            Info.TypeDefIndex = TypeIndex;
            return Info;
        }

        // 通过类型全限定名推断栈类型
        FString FullName = TypeInfo->Namespace.empty()
            ? TypeInfo->Name
            : TypeInfo->Namespace + "." + TypeInfo->Name;
        Info.Type = CsTypeToStackType(FullName);
        Info.Size = GetStackTypeSize(Info.Type);
        Info.bIsUnsigned = IsCsUnsignedType(FullName);
        Info.TypeDefIndex = TypeIndex;
        return Info;
    }

    FIrRuntime::FIrRuntime()
        : bInitialized_(false)
        , GCIntegration_(FIrGCIntegration::Get())
        , ObjectAllocator_(FIrObjectAllocator::Get())
    {
    }

    FIrRuntime::~FIrRuntime()
    {
        if (bInitialized_)
        {
            Shutdown();
        }
    }

    bool FIrRuntime::Initialize(const FRuntimeConfig& Config)
    {
        if (bInitialized_)
        {
            return true;
        }

        Config_ = Config;

        // 第一步：初始化 GC 集成 
        if (Config_.bEnableGcIntegration)
        {
            if (!GCIntegration_.Initialize())
            {
                std::cerr << "[IrRuntime] 警告：GC 集成初始化失败，将使用回退模式" << std::endl;
            }
        }

        // 第二步：初始化对象分配器，设置类型注册表引用 
        ObjectAllocator_.SetTypeRegistry(&TypeRegistry_);

        // 第三步：初始化 AOT 桥接器 
        if (!AotBridge_.Initialize())
        {
            std::cerr << "[IrRuntime] 警告：AOT 桥接器初始化失败" << std::endl;
        }

        // 第四步：初始化调用分发器，设置解释器引用 
        FIrCallDispatcher::SetInterpreter(&Interpreter_);

        // 第五步：初始化 DHE 管理器
        if (Config_.bEnableDhe)
        {
            if (!DheManager_.Initialize())
            {
                std::cerr << "[IrRuntime] 警告：DHE 管理器初始化失败" << std::endl;
            }
        }

        // 第六步：设置组件间的交叉引用
        // 解释器使用默认最大调用栈深度，可通过配置调整
        // 注意：FIrInterpreter 的构造函数接受 MaxCallDepth 参数，
        // 但 Interpreter_ 已在初始化列表中默认构造，此处通过重新赋值设置
        Interpreter_ = FIrInterpreter(Config_.MaxCallStackDepth);

        // 更新CallDispatcher的解释器引用（Interpreter_已重新赋值）
        FIrCallDispatcher::SetInterpreter(&Interpreter_);

        // 第六步半：初始化VTablePatcher并连接到DheManager
        // 必须在Interpreter_重新赋值之后，否则VTablePatcher持有的指针会失效
        if (Config_.bEnableDhe)
        {
            if (!VTablePatcher_.Initialize(&Interpreter_))
            {
                std::cerr << "[IrRuntime] 警告：VTablePatcher 初始化失败" << std::endl;
            }
            else
            {
                // 探测IL2CPP偏移量
                if (!VTablePatcher_.ProbeIl2cppOffsets())
                {
                    std::cerr << "[IrRuntime] 警告：IL2CPP 偏移量探测失败，使用默认偏移" << std::endl;
                }

                // 将VTablePatcher连接到DheManager
                DheManager_.SetVTablePatcher(&VTablePatcher_);
            }
        }

        bInitialized_ = true;

        if (Config_.bVerbose)
        {
            std::cout << "[IrRuntime] 运行时初始化完成" << std::endl;
            std::cout << "  最大调用栈深度: " << Config_.MaxCallStackDepth << std::endl;
            std::cout << "  最大对象大小: " << Config_.MaxObjectSize << std::endl;
            std::cout << "  GC 集成: " << (Config_.bEnableGcIntegration ? "启用" : "禁用") << std::endl;
            std::cout << "  DHE 模式: " << (Config_.bEnableDhe ? "启用" : "禁用") << std::endl;
        }

        return true;
    }

    void FIrRuntime::Shutdown()
    {
        if (!bInitialized_)
        {
            return;
        }

        // 按初始化的逆序关闭组件

        // 关闭 DHE 管理器
        if (Config_.bEnableDhe)
        {
            DheManager_.Shutdown();
        }

        // 关闭 VTablePatcher（恢复所有已修补的虚表）
        if (Config_.bEnableDhe)
        {
            VTablePatcher_.Shutdown();
        }

        // 关闭 AOT 桥接器
        AotBridge_.Shutdown();

        // 清空调用分发器的注册数据（AOT函数、虚表、接口映射）
        FIrCallDispatcher::Clear();

        // 清空注册表
        MethodRegistry_.Clear();
        FieldRegistry_.Clear();
        TypeRegistry_.Clear();

        // 重置解释器，清空其内部的方法注册表、类型注册表和字符串表
        Interpreter_ = FIrInterpreter(Config_.MaxCallStackDepth);

        // 关闭 GC 集成
        if (Config_.bEnableGcIntegration)
        {
            GCIntegration_.Shutdown();
        }

        // 重置调用分发器的解释器引用
        FIrCallDispatcher::SetInterpreter(nullptr);

        bInitialized_ = false;

        if (Config_.bVerbose)
        {
            std::cout << "[IrRuntime] 运行时已关闭" << std::endl;
        }
    }

    bool FIrRuntime::LoadHotUpdateDll(const FString& DllPath)
    {
        if (!bInitialized_)
        {
            std::cerr << "[IrRuntime] 错误：运行时未初始化" << std::endl;
            return false;
        }

        if (Config_.bVerbose)
        {
            std::cout << "[IrRuntime] 加载热更新 DLL: " << DllPath << std::endl;
        }

        // 第一步：使用 DllLoader 加载文件 
        if (!DllLoader_.LoadFromFile(DllPath))
        {
            std::cerr << "[IrRuntime] 错误：DLL 加载失败: " << DllPath << std::endl;
            return false;
        }

        // 获取模块名和加载的数据 
        FString ModuleName = DllPath;
        // 提取文件名作为模块名 
        size_t LastSlash = DllPath.find_last_of("/\\");
        if (LastSlash != FString::npos)
        {
            ModuleName = DllPath.substr(LastSlash + 1);
        }
        // 移除扩展名 
        size_t LastDot = ModuleName.find_last_of('.');
        if (LastDot != FString::npos)
        {
            ModuleName = ModuleName.substr(0, LastDot);
        }

        FIrLoadedModule* LoadedModule = DllLoader_.GetLoadedModule(ModuleName);
        if (!LoadedModule)
        {
            std::cerr << "[IrRuntime] 错误：无法获取已加载模块: " << ModuleName << std::endl;
            return false;
        }

        // 第二步：使用 MetadataLoader 加载并注册元数据 
        if (!MetadataLoader_.LoadFromDll(LoadedModule->Data))
        {
            std::cerr << "[IrRuntime] 错误：元数据加载失败: " << DllPath << std::endl;
            return false;
        }

        // 将 MetadataLoader 中的注册表数据同步到运行时注册表
        // 类型注册
        FIrTypeRegistry& MetaTypeReg = MetadataLoader_.GetTypeRegistry();
        for (int32_t i = 0; i < MetaTypeReg.GetTypeCount(); ++i)
        {
            FIrRuntimeTypeInfo* TypeInfo = MetaTypeReg.GetRuntimeType(i);
            if (TypeInfo)
            {
                // 检查是否已注册
                FString FullName = TypeInfo->Namespace.empty()
                    ? TypeInfo->Name
                    : TypeInfo->Namespace + "." + TypeInfo->Name;
                if (TypeRegistry_.FindByName(FullName) < 0)
                {
                    TypeRegistry_.RegisterType(*TypeInfo);
                }

                // 注册类型到解释器的类型注册表
                FIrTypeEntry TypeEntry;
                TypeEntry.TypeDefIndex = TypeInfo->TypeDefIndex;
                TypeEntry.InstanceSize = TypeInfo->InstanceSize;
                TypeEntry.VirtualMethodCount = TypeInfo->VirtualMethodCount;
                TypeEntry.ParentTypeIndex = TypeInfo->ParentTypeIndex;
                TypeEntry.VTablePtr = TypeInfo->VTablePtr;
                TypeEntry.InterfaceMapPtr = nullptr;
                TypeEntry.Flags = TypeInfo->Flags;
                TypeEntry.InterfaceIndices = TypeInfo->InterfaceIndices;
                Interpreter_.RegisterType(TypeInfo->TypeDefIndex, TypeEntry);
            }
        }

        // 方法注册
        FIrMethodRegistry& MetaMethodReg = MetadataLoader_.GetMethodRegistry();
        for (int32_t i = 0; i < MetaMethodReg.GetMethodCount(); ++i)
        {
            FIrRuntimeMethodInfo* MethodInfo = MetaMethodReg.GetRuntimeMethod(i);
            if (MethodInfo)
            {
                // 计算异常处理表切片指针（指向全局 ExHandlers 数组的起始位置）
                const FIrpSerializedExHandler* ExHandlersPtr = nullptr;
                if (MethodInfo->ExHandlerCount > 0
                    && MethodInfo->ExHandlerStartIndex >= 0
                    && MethodInfo->ExHandlerStartIndex < static_cast<int32_t>(MetadataLoader_.GetDllData().ExHandlers.size()))
                {
                    ExHandlersPtr = MetadataLoader_.GetDllData().ExHandlers.data() + MethodInfo->ExHandlerStartIndex;
                }

                // 注册到解释器
                if (MethodInfo->IrCodeOffset >= 0 && MethodInfo->IrCodeSize > 0)
                {
                    FIrMethodEntry Entry;
                    Entry.MethodDefIndex = MethodInfo->MethodDefIndex;
                    Entry.MethodBody = MetadataLoader_.GetDllData().IrCodeData.data() + MethodInfo->IrCodeOffset;
                    Entry.MethodBodySize = MethodInfo->IrCodeSize;
                    Entry.LocalCount = MethodInfo->LocalCount;
                    Entry.ParamCount = MethodInfo->ParamCount;
                    Entry.RegCount = MethodInfo->RegCount;
                    // 根据返回类型索引推断栈类型
                    Entry.ReturnType = ResolveStackTypeFromTypeIndex(MethodInfo->ReturnTypeIndex, MetaTypeReg);
                    Entry.bIsAot = false;
                    Entry.ExHandlers = ExHandlersPtr;
                    Entry.ExHandlerCount = MethodInfo->ExHandlerCount;
                    // 解析参数类型数组，供跳板分发函数按类型从整数/浮点寄存器或栈正确提取参数
                    // 版本 3 升级：使用 FIrpStackTypeInfo 携带 TypeDefIndex，支持 struct 参数 ABI 分类
                    Entry.ParamTypes.reserve(MethodInfo->ParameterTypeIndices.size());
                    for (int32_t ParamTypeIdx : MethodInfo->ParameterTypeIndices)
                    {
                        Entry.ParamTypes.push_back(ResolveStackTypeInfoFromTypeIndex(ParamTypeIdx, MetaTypeReg));
                    }
                    // 版本 3 新增：填充返回类型大小和类型定义索引
                    Entry.ReturnTypeSize = MethodInfo->ReturnTypeSize;
                    Entry.ReturnTypeDefIndex = (MethodInfo->ReturnTypeIndex >= 0) ? MethodInfo->ReturnTypeIndex : INDEX_NONE;
                    Interpreter_.RegisterMethod(MethodInfo->MethodDefIndex, Entry);
                }
                // AOT方法（无IR体）也注册到解释器，标记为AOT方法
                else if (MethodInfo->IrCodeOffset < 0)
                {
                    FIrMethodEntry Entry;
                    Entry.MethodDefIndex = MethodInfo->MethodDefIndex;
                    Entry.MethodBody = nullptr;
                    Entry.MethodBodySize = 0;
                    Entry.LocalCount = MethodInfo->LocalCount;
                    Entry.ParamCount = MethodInfo->ParamCount;
                    Entry.RegCount = MethodInfo->RegCount;
                    Entry.ReturnType = ResolveStackTypeFromTypeIndex(MethodInfo->ReturnTypeIndex, MetaTypeReg);
                    Entry.bIsAot = true;
                    Entry.ExHandlers = ExHandlersPtr;
                    Entry.ExHandlerCount = MethodInfo->ExHandlerCount;
                    // AOT方法同样解析参数类型数组，跳板分发函数需要参数类型信息才能正确提取参数
                    // 版本 3 升级：使用 FIrpStackTypeInfo 携带 TypeDefIndex，支持 struct 参数 ABI 分类
                    Entry.ParamTypes.reserve(MethodInfo->ParameterTypeIndices.size());
                    for (int32_t ParamTypeIdx : MethodInfo->ParameterTypeIndices)
                    {
                        Entry.ParamTypes.push_back(ResolveStackTypeInfoFromTypeIndex(ParamTypeIdx, MetaTypeReg));
                    }
                    // 版本 3 新增：填充返回类型大小和类型定义索引
                    Entry.ReturnTypeSize = MethodInfo->ReturnTypeSize;
                    Entry.ReturnTypeDefIndex = (MethodInfo->ReturnTypeIndex >= 0) ? MethodInfo->ReturnTypeIndex : INDEX_NONE;
                    Interpreter_.RegisterMethod(MethodInfo->MethodDefIndex, Entry);
                }

                // 注册到运行时方法注册表
                FString FullName = MethodInfo->Name;
                if (MethodInfo->DeclaringTypeIndex >= 0)
                {
                    FIrRuntimeTypeInfo* DeclType = TypeRegistry_.GetRuntimeType(MethodInfo->DeclaringTypeIndex);
                    if (DeclType)
                    {
                        FString TypeFullName = DeclType->Namespace.empty()
                            ? DeclType->Name
                            : DeclType->Namespace + "." + DeclType->Name;
                        FullName = TypeFullName + "::" + MethodInfo->Name;
                    }
                }
                if (MethodRegistry_.FindByName(FullName) < 0)
                {
                    MethodRegistry_.RegisterMethod(*MethodInfo);
                }
            }
        }

        // 字段注册
        FIrFieldRegistry& MetaFieldReg = MetadataLoader_.GetFieldRegistry();
        for (int32_t i = 0; i < MetaFieldReg.GetFieldCount(); ++i)
        {
            FIrRuntimeFieldInfo* FieldInfo = MetaFieldReg.GetRuntimeField(i);
            if (FieldInfo)
            {
                FString FullName = FieldInfo->Name;
                if (FieldInfo->DeclaringTypeIndex >= 0)
                {
                    FIrRuntimeTypeInfo* DeclType = TypeRegistry_.GetRuntimeType(FieldInfo->DeclaringTypeIndex);
                    if (DeclType)
                    {
                        FString TypeFullName = DeclType->Namespace.empty()
                            ? DeclType->Name
                            : DeclType->Namespace + "." + DeclType->Name;
                        FullName = TypeFullName + "::" + FieldInfo->Name;
                    }
                }
                if (FieldRegistry_.FindByName(FullName) < 0)
                {
                    FieldRegistry_.RegisterField(*FieldInfo);
                }
            }
        }

        // 注册字符串表到解释器
        for (int32_t i = 0; i < static_cast<int32_t>(MetadataLoader_.GetDllData().StringTable.size()); ++i)
        {
            Interpreter_.RegisterString(i, MetadataLoader_.GetDllData().StringTable[i]);
        }

        // 注册 AOT 方法引用到调用分发器
        // DLL 中的 AotMethodRefs 记录了热更新代码引用的 AOT 方法，
        // 尝试通过 AotBridge 解析并注册到 CallDispatcher
        const FIrRuntimeDllData& DllData = MetadataLoader_.GetDllData();
        for (int32_t i = 0; i < static_cast<int32_t>(DllData.AotMethodRefs.size()); ++i)
        {
            const FIrpSerializedAotMethodRef& AotRef = DllData.AotMethodRefs[i];

            // 从字符串表获取方法名、类型名和命名空间
            FString MethodName;
            FString TypeName;
            FString TypeNamespace;
            if (AotRef.MethodNameStringRef >= 0 && AotRef.MethodNameStringRef < static_cast<int32_t>(DllData.StringTable.size()))
            {
                MethodName = DllData.StringTable[AotRef.MethodNameStringRef];
            }
            if (AotRef.TypeNameStringRef >= 0 && AotRef.TypeNameStringRef < static_cast<int32_t>(DllData.StringTable.size()))
            {
                TypeName = DllData.StringTable[AotRef.TypeNameStringRef];
            }
            if (AotRef.TypeNamespaceStringRef >= 0 && AotRef.TypeNamespaceStringRef < static_cast<int32_t>(DllData.StringTable.size()))
            {
                TypeNamespace = DllData.StringTable[AotRef.TypeNamespaceStringRef];
            }

            // 优先通过 Token 解析 AOT 方法
            if (AotRef.MethodToken != 0)
            {
                void* FuncPtr = AotBridge_.ResolveAotMethodByName(MethodName, TypeName, TypeNamespace);
                if (FuncPtr)
                {
                    // 从 Token 提取方法索引（MethodDef Token 格式：0x06XXXXXX）
                    uint32_t Table = AotRef.MethodToken >> 24;
                    if (Table == 0x06)
                    {
                        int32_t MethodIndex = static_cast<int32_t>(AotRef.MethodToken & 0x00FFFFFF) - 1;
                        if (MethodIndex >= 0)
                        {
                            FIrCallDispatcher::RegisterAotFunction(MethodIndex,
                                reinterpret_cast<FIrAotFunctionPtr>(FuncPtr));
                        }
                    }
                }
            }
            else
            {
                // 通过名称解析 AOT 方法
                void* FuncPtr = AotBridge_.ResolveAotMethodByName(MethodName, TypeName, TypeNamespace);
                if (FuncPtr)
                {
                    // 尝试在方法注册表中查找对应的方法索引
                    FString FullName = TypeNamespace.empty()
                        ? TypeName + "::" + MethodName
                        : TypeNamespace + "." + TypeName + "::" + MethodName;
                    int32_t MethodIndex = MethodRegistry_.FindByName(FullName);
                    if (MethodIndex >= 0)
                    {
                        FIrCallDispatcher::RegisterAotFunction(MethodIndex,
                            reinterpret_cast<FIrAotFunctionPtr>(FuncPtr));
                    }
                }
            }
        }

        // 扫描方法元数据，注册 Delegate.Combine 和 Delegate.Remove 方法索引 
        // 这两个静态方法需要在 IrpCall 分发前拦截，以支持多播委托链的构建和拆解 
        for (int32_t i = 0; i < MetaMethodReg.GetMethodCount(); ++i)
        {
            FIrRuntimeMethodInfo* MethodInfo = MetaMethodReg.GetRuntimeMethod(i);
            if (MethodInfo == nullptr)
            {
                continue;
            }

            // 仅检查方法名为 Combine 或 Remove 的方法 
            if (MethodInfo->Name != "Combine" && MethodInfo->Name != "Remove")
            {
                continue;
            }

            // 检查声明类型是否为 System.Delegate 或 System.MulticastDelegate 
            if (MethodInfo->DeclaringTypeIndex < 0)
            {
                continue;
            }

            FIrRuntimeTypeInfo* DeclType = MetaTypeReg.GetRuntimeType(MethodInfo->DeclaringTypeIndex);
            if (DeclType == nullptr)
            {
                continue;
            }

            FString TypeFullName = DeclType->Namespace.empty()
                ? DeclType->Name
                : DeclType->Namespace + "." + DeclType->Name;

            if (TypeFullName != "System.Delegate" && TypeFullName != "System.MulticastDelegate")
            {
                continue;
            }

            // 注册到 CallDispatcher 的特殊方法索引集合 
            if (MethodInfo->Name == "Combine")
            {
                FIrCallDispatcher::RegisterDelegateCombine(MethodInfo->MethodDefIndex);
            }
            else // "Remove"
            {
                FIrCallDispatcher::RegisterDelegateRemove(MethodInfo->MethodDefIndex);
            }
        }

        // 扫描 AOT 方法引用，补充注册 Delegate.Combine 和 Delegate.Remove 方法索引 
        // 核心框架方法（如 System.Delegate.Combine）通常作为 AOT 方法被引用， 
        // 可能不在热更新 DLL 的方法定义中，需要从 AotMethodRefs 补充扫描 
        for (int32_t i = 0; i < static_cast<int32_t>(DllData.AotMethodRefs.size()); ++i)
        {
            const FIrpSerializedAotMethodRef& AotRef = DllData.AotMethodRefs[i];

            FString MethodName;
            FString TypeName;
            FString TypeNamespace;
            if (AotRef.MethodNameStringRef >= 0 && AotRef.MethodNameStringRef < static_cast<int32_t>(DllData.StringTable.size()))
            {
                MethodName = DllData.StringTable[AotRef.MethodNameStringRef];
            }
            if (AotRef.TypeNameStringRef >= 0 && AotRef.TypeNameStringRef < static_cast<int32_t>(DllData.StringTable.size()))
            {
                TypeName = DllData.StringTable[AotRef.TypeNameStringRef];
            }
            if (AotRef.TypeNamespaceStringRef >= 0 && AotRef.TypeNamespaceStringRef < static_cast<int32_t>(DllData.StringTable.size()))
            {
                TypeNamespace = DllData.StringTable[AotRef.TypeNamespaceStringRef];
            }

            // 仅检查方法名为 Combine 或 Remove 的 AOT 方法引用 
            if (MethodName != "Combine" && MethodName != "Remove")
            {
                continue;
            }

            // 检查声明类型是否为 System.Delegate 或 System.MulticastDelegate 
            FString TypeFullName = TypeNamespace.empty()
                ? TypeName
                : TypeNamespace + "." + TypeName;

            if (TypeFullName != "System.Delegate" && TypeFullName != "System.MulticastDelegate")
            {
                continue;
            }

            // 解析方法索引：优先通过 Token，其次通过名称查找 
            int32_t MethodIndex = INDEX_NONE;
            if (AotRef.MethodToken != 0)
            {
                uint32_t Table = AotRef.MethodToken >> 24;
                if (Table == 0x06) // MethodDef 表 
                {
                    MethodIndex = static_cast<int32_t>(AotRef.MethodToken & 0x00FFFFFF) - 1;
                }
            }
            else
            {
                FString FullMethodName = TypeNamespace.empty()
                    ? TypeName + "::" + MethodName
                    : TypeNamespace + "." + TypeName + "::" + MethodName;
                MethodIndex = MethodRegistry_.FindByName(FullMethodName);
            }

            if (MethodIndex >= 0)
            {
                if (MethodName == "Combine")
                {
                    FIrCallDispatcher::RegisterDelegateCombine(MethodIndex);
                }
                else // "Remove"
                {
                    FIrCallDispatcher::RegisterDelegateRemove(MethodIndex);
                }
            }
        }

        // 注册虚表和接口映射到调用分发器
        // 遍历所有类型，为有虚方法的类型构建虚表，为实现了接口的类型构建接口映射
        for (int32_t i = 0; i < MetaTypeReg.GetTypeCount(); ++i)
        {
            FIrRuntimeTypeInfo* TypeInfo = MetaTypeReg.GetRuntimeType(i);
            if (!TypeInfo)
            {
                continue;
            }

            // 构建虚表：遍历类型的方法列表，收集有虚表槽位的方法
            if (TypeInfo->VirtualMethodCount > 0)
            {
                TArray<FIrVTableEntry> VTableEntries;
                // 预分配虚表大小
                VTableEntries.resize(TypeInfo->VirtualMethodCount);
                for (int32_t v = 0; v < TypeInfo->VirtualMethodCount; ++v)
                {
                    VTableEntries[v].MethodIndex = INDEX_NONE;
                    VTableEntries[v].FuncPtr = nullptr;
                }

                // 遍历类型的方法，填充虚表槽位
                for (int32_t m = 0; m < static_cast<int32_t>(TypeInfo->MethodIndices.size()); ++m)
                {
                    int32_t MethodIdx = TypeInfo->MethodIndices[m];
                    FIrRuntimeMethodInfo* MethodInfo = MetaMethodReg.GetRuntimeMethod(MethodIdx);
                    if (MethodInfo && MethodInfo->Slot >= 0 && MethodInfo->Slot < TypeInfo->VirtualMethodCount)
                    {
                        FIrVTableEntry& VtEntry = VTableEntries[MethodInfo->Slot];
                        VtEntry.MethodIndex = MethodInfo->MethodDefIndex;
                        // 检查是否为 AOT 方法，如果是则获取函数指针
                        if (FIrCallDispatcher::IsAotMethod(MethodInfo->MethodDefIndex))
                        {
                            VtEntry.FuncPtr = FIrCallDispatcher::GetAotFunction(MethodInfo->MethodDefIndex);
                        }
                        else
                        {
                            VtEntry.FuncPtr = nullptr;
                        }
                    }
                }

                FIrCallDispatcher::RegisterVTable(TypeInfo->TypeDefIndex,
                    VTableEntries.data(), static_cast<int32_t>(VTableEntries.size()));
            }

            // 构建接口映射：遍历类型实现的接口，建立接口方法到实现方法的映射
            if (!TypeInfo->InterfaceIndices.empty())
            {
                TArray<FIrInterfaceMapEntry> IfaceMapEntries;
                for (int32_t ifc = 0; ifc < static_cast<int32_t>(TypeInfo->InterfaceIndices.size()); ++ifc)
                {
                    int32_t InterfaceTypeIdx = TypeInfo->InterfaceIndices[ifc];
                    FIrRuntimeTypeInfo* InterfaceTypeInfo = MetaTypeReg.GetRuntimeType(InterfaceTypeIdx);
                    if (!InterfaceTypeInfo)
                    {
                        continue;
                    }

                    // 遍历接口的所有方法，查找实现类中的对应方法
                    for (int32_t im = 0; im < static_cast<int32_t>(InterfaceTypeInfo->MethodIndices.size()); ++im)
                    {
                        int32_t InterfaceMethodIdx = InterfaceTypeInfo->MethodIndices[im];
                        FIrRuntimeMethodInfo* InterfaceMethodInfo = MetaMethodReg.GetRuntimeMethod(InterfaceMethodIdx);
                        if (!InterfaceMethodInfo)
                        {
                            continue;
                        }

                        // 在实现类型中查找与接口方法匹配的方法（通过名称和签名）
                        // 简化实现：通过接口方法的 Slot 查找实现类中同 Slot 的方法
                        FIrInterfaceMapEntry MapEntry;
                        MapEntry.InterfaceTypeIndex = InterfaceTypeIdx;
                        MapEntry.InterfaceMethodIndex = InterfaceMethodInfo->MethodDefIndex;
                        MapEntry.ImplMethodIndex = INDEX_NONE;
                        MapEntry.FuncPtr = nullptr;

                        // 遍历实现类的方法，查找匹配的实现
                        for (int32_t tm = 0; tm < static_cast<int32_t>(TypeInfo->MethodIndices.size()); ++tm)
                        {
                            int32_t TypeMethodIdx = TypeInfo->MethodIndices[tm];
                            FIrRuntimeMethodInfo* TypeMethodInfo = MetaMethodReg.GetRuntimeMethod(TypeMethodIdx);
                            if (TypeMethodInfo && TypeMethodInfo->Name == InterfaceMethodInfo->Name
                                && TypeMethodInfo->Slot == InterfaceMethodInfo->Slot)
                            {
                                MapEntry.ImplMethodIndex = TypeMethodInfo->MethodDefIndex;
                                if (FIrCallDispatcher::IsAotMethod(TypeMethodInfo->MethodDefIndex))
                                {
                                    MapEntry.FuncPtr = FIrCallDispatcher::GetAotFunction(TypeMethodInfo->MethodDefIndex);
                                }
                                break;
                            }
                        }

                        IfaceMapEntries.push_back(MapEntry);
                    }
                }

                if (!IfaceMapEntries.empty())
                {
                    FIrCallDispatcher::RegisterInterfaceMap(TypeInfo->TypeDefIndex,
                        IfaceMapEntries.data(), static_cast<int32_t>(IfaceMapEntries.size()));
                }
            }
        }

        // 第三步：如果 DHE 启用，使用 DheManager 应用补丁
        if (Config_.bEnableDhe)
        {
            // 版本校验 
            FIrVersionChecker VersionChecker;
            if (!MetadataLoader_.GetDllData().Header.empty())
            {
                const FIrpDllHeader& DllHeader = MetadataLoader_.GetDllData().Header[0];
                if (!VersionChecker.VerifyDllCompatibility(DllHeader))
                {
                    std::cerr << "[IrRuntime] 警告：热更新 DLL 与当前 AOT 构建不兼容" << std::endl;
                }
            }

            // 通过 DHE 管理器应用方法替换和新增 
            if (!DheManager_.LoadHotUpdateDllFromMemory(LoadedModule->Data))
            {
                std::cerr << "[IrRuntime] 警告：DHE 补丁应用失败" << std::endl;
            }
        }

        if (Config_.bVerbose)
        {
            std::cout << "[IrRuntime] 热更新 DLL 加载完成: " << DllPath << std::endl;
            std::cout << "  类型数: " << TypeRegistry_.GetTypeCount() << std::endl;
            std::cout << "  方法数: " << MethodRegistry_.GetMethodCount() << std::endl;
            std::cout << "  字段数: " << FieldRegistry_.GetFieldCount() << std::endl;
        }

        return true;
    }

    bool FIrRuntime::LoadHotUpdateDllFromMemory(const TArray<uint8_t>& DllData)
    {
        if (!bInitialized_)
        {
            std::cerr << "[IrRuntime] 错误：运行时未初始化" << std::endl;
            return false;
        }

        if (Config_.bVerbose)
        {
            std::cout << "[IrRuntime] 从内存加载热更新 DLL，数据大小: "
                << DllData.size() << " 字节" << std::endl;
        }

        // 第一步：使用 DllLoader 从内存加载 
        if (!DllLoader_.LoadFromMemory(DllData))
        {
            std::cerr << "[IrRuntime] 错误：从内存加载 DLL 失败" << std::endl;
            return false;
        }

        // 获取模块信息 
        FString ModuleName = "memory_module";
        FIrLoadedModule* LoadedModule = DllLoader_.GetLoadedModule(ModuleName);
        if (!LoadedModule)
        {
            std::cerr << "[IrRuntime] 错误：无法获取已加载的内存模块" << std::endl;
            return false;
        }

        // 第二步：使用 MetadataLoader 加载并注册元数据 
        if (!MetadataLoader_.LoadFromDll(LoadedModule->Data))
        {
            std::cerr << "[IrRuntime] 错误：元数据加载失败" << std::endl;
            return false;
        }

        // 同步注册表数据（与 LoadHotUpdateDll 相同的逻辑）
        FIrTypeRegistry& MetaTypeReg = MetadataLoader_.GetTypeRegistry();
        for (int32_t i = 0; i < MetaTypeReg.GetTypeCount(); ++i)
        {
            FIrRuntimeTypeInfo* TypeInfo = MetaTypeReg.GetRuntimeType(i);
            if (TypeInfo)
            {
                FString FullName = TypeInfo->Namespace.empty()
                    ? TypeInfo->Name
                    : TypeInfo->Namespace + "." + TypeInfo->Name;
                if (TypeRegistry_.FindByName(FullName) < 0)
                {
                    TypeRegistry_.RegisterType(*TypeInfo);
                }

                // 注册类型到解释器的类型注册表
                FIrTypeEntry TypeEntry;
                TypeEntry.TypeDefIndex = TypeInfo->TypeDefIndex;
                TypeEntry.InstanceSize = TypeInfo->InstanceSize;
                TypeEntry.VirtualMethodCount = TypeInfo->VirtualMethodCount;
                TypeEntry.ParentTypeIndex = TypeInfo->ParentTypeIndex;
                TypeEntry.VTablePtr = TypeInfo->VTablePtr;
                TypeEntry.InterfaceMapPtr = nullptr;
                TypeEntry.Flags = TypeInfo->Flags;
                TypeEntry.InterfaceIndices = TypeInfo->InterfaceIndices;
                Interpreter_.RegisterType(TypeInfo->TypeDefIndex, TypeEntry);
            }
        }

        FIrMethodRegistry& MetaMethodReg = MetadataLoader_.GetMethodRegistry();
        for (int32_t i = 0; i < MetaMethodReg.GetMethodCount(); ++i)
        {
            FIrRuntimeMethodInfo* MethodInfo = MetaMethodReg.GetRuntimeMethod(i);
            if (MethodInfo)
            {
                // 计算异常处理表切片指针（指向全局 ExHandlers 数组的起始位置）
                const FIrpSerializedExHandler* ExHandlersPtr = nullptr;
                if (MethodInfo->ExHandlerCount > 0
                    && MethodInfo->ExHandlerStartIndex >= 0
                    && MethodInfo->ExHandlerStartIndex < static_cast<int32_t>(MetadataLoader_.GetDllData().ExHandlers.size()))
                {
                    ExHandlersPtr = MetadataLoader_.GetDllData().ExHandlers.data() + MethodInfo->ExHandlerStartIndex;
                }

                // 注册到解释器
                if (MethodInfo->IrCodeOffset >= 0 && MethodInfo->IrCodeSize > 0)
                {
                    FIrMethodEntry Entry;
                    Entry.MethodDefIndex = MethodInfo->MethodDefIndex;
                    Entry.MethodBody = MetadataLoader_.GetDllData().IrCodeData.data() + MethodInfo->IrCodeOffset;
                    Entry.MethodBodySize = MethodInfo->IrCodeSize;
                    Entry.LocalCount = MethodInfo->LocalCount;
                    Entry.ParamCount = MethodInfo->ParamCount;
                    Entry.RegCount = MethodInfo->RegCount;
                    // 根据返回类型索引推断栈类型
                    Entry.ReturnType = ResolveStackTypeFromTypeIndex(MethodInfo->ReturnTypeIndex, MetaTypeReg);
                    Entry.bIsAot = false;
                    Entry.ExHandlers = ExHandlersPtr;
                    Entry.ExHandlerCount = MethodInfo->ExHandlerCount;
                    // 解析参数类型数组，供跳板分发函数按类型从整数/浮点寄存器或栈正确提取参数
                    // 版本 3 升级：使用 FIrpStackTypeInfo 携带 TypeDefIndex，支持 struct 参数 ABI 分类
                    Entry.ParamTypes.reserve(MethodInfo->ParameterTypeIndices.size());
                    for (int32_t ParamTypeIdx : MethodInfo->ParameterTypeIndices)
                    {
                        Entry.ParamTypes.push_back(ResolveStackTypeInfoFromTypeIndex(ParamTypeIdx, MetaTypeReg));
                    }
                    // 版本 3 新增：填充返回类型大小和类型定义索引
                    Entry.ReturnTypeSize = MethodInfo->ReturnTypeSize;
                    Entry.ReturnTypeDefIndex = (MethodInfo->ReturnTypeIndex >= 0) ? MethodInfo->ReturnTypeIndex : INDEX_NONE;
                    Interpreter_.RegisterMethod(MethodInfo->MethodDefIndex, Entry);
                }
                // AOT方法（无IR体）也注册到解释器，标记为AOT方法
                else if (MethodInfo->IrCodeOffset < 0)
                {
                    FIrMethodEntry Entry;
                    Entry.MethodDefIndex = MethodInfo->MethodDefIndex;
                    Entry.MethodBody = nullptr;
                    Entry.MethodBodySize = 0;
                    Entry.LocalCount = MethodInfo->LocalCount;
                    Entry.ParamCount = MethodInfo->ParamCount;
                    Entry.RegCount = MethodInfo->RegCount;
                    Entry.ReturnType = ResolveStackTypeFromTypeIndex(MethodInfo->ReturnTypeIndex, MetaTypeReg);
                    Entry.bIsAot = true;
                    Entry.ExHandlers = ExHandlersPtr;
                    Entry.ExHandlerCount = MethodInfo->ExHandlerCount;
                    // AOT方法同样解析参数类型数组，跳板分发函数需要参数类型信息才能正确提取参数
                    // 版本 3 升级：使用 FIrpStackTypeInfo 携带 TypeDefIndex，支持 struct 参数 ABI 分类
                    Entry.ParamTypes.reserve(MethodInfo->ParameterTypeIndices.size());
                    for (int32_t ParamTypeIdx : MethodInfo->ParameterTypeIndices)
                    {
                        Entry.ParamTypes.push_back(ResolveStackTypeInfoFromTypeIndex(ParamTypeIdx, MetaTypeReg));
                    }
                    // 版本 3 新增：填充返回类型大小和类型定义索引
                    Entry.ReturnTypeSize = MethodInfo->ReturnTypeSize;
                    Entry.ReturnTypeDefIndex = (MethodInfo->ReturnTypeIndex >= 0) ? MethodInfo->ReturnTypeIndex : INDEX_NONE;
                    Interpreter_.RegisterMethod(MethodInfo->MethodDefIndex, Entry);
                }

                FString FullName = MethodInfo->Name;
                if (MethodInfo->DeclaringTypeIndex >= 0)
                {
                    FIrRuntimeTypeInfo* DeclType = TypeRegistry_.GetRuntimeType(MethodInfo->DeclaringTypeIndex);
                    if (DeclType)
                    {
                        FString TypeFullName = DeclType->Namespace.empty()
                            ? DeclType->Name
                            : DeclType->Namespace + "." + DeclType->Name;
                        FullName = TypeFullName + "::" + MethodInfo->Name;
                    }
                }
                if (MethodRegistry_.FindByName(FullName) < 0)
                {
                    MethodRegistry_.RegisterMethod(*MethodInfo);
                }
            }
        }

        FIrFieldRegistry& MetaFieldReg = MetadataLoader_.GetFieldRegistry();
        for (int32_t i = 0; i < MetaFieldReg.GetFieldCount(); ++i)
        {
            FIrRuntimeFieldInfo* FieldInfo = MetaFieldReg.GetRuntimeField(i);
            if (FieldInfo)
            {
                FString FullName = FieldInfo->Name;
                if (FieldInfo->DeclaringTypeIndex >= 0)
                {
                    FIrRuntimeTypeInfo* DeclType = TypeRegistry_.GetRuntimeType(FieldInfo->DeclaringTypeIndex);
                    if (DeclType)
                    {
                        FString TypeFullName = DeclType->Namespace.empty()
                            ? DeclType->Name
                            : DeclType->Namespace + "." + DeclType->Name;
                        FullName = TypeFullName + "::" + FieldInfo->Name;
                    }
                }
                if (FieldRegistry_.FindByName(FullName) < 0)
                {
                    FieldRegistry_.RegisterField(*FieldInfo);
                }
            }
        }

        // 注册字符串表到解释器
        for (int32_t i = 0; i < static_cast<int32_t>(MetadataLoader_.GetDllData().StringTable.size()); ++i)
        {
            Interpreter_.RegisterString(i, MetadataLoader_.GetDllData().StringTable[i]);
        }

        // 注册 AOT 方法引用到调用分发器
        const FIrRuntimeDllData& DllDataRef = MetadataLoader_.GetDllData();
        for (int32_t i = 0; i < static_cast<int32_t>(DllDataRef.AotMethodRefs.size()); ++i)
        {
            const FIrpSerializedAotMethodRef& AotRef = DllDataRef.AotMethodRefs[i];

            // 从字符串表获取方法名、类型名和命名空间
            FString MethodName;
            FString TypeName;
            FString TypeNamespace;
            if (AotRef.MethodNameStringRef >= 0 && AotRef.MethodNameStringRef < static_cast<int32_t>(DllDataRef.StringTable.size()))
            {
                MethodName = DllDataRef.StringTable[AotRef.MethodNameStringRef];
            }
            if (AotRef.TypeNameStringRef >= 0 && AotRef.TypeNameStringRef < static_cast<int32_t>(DllDataRef.StringTable.size()))
            {
                TypeName = DllDataRef.StringTable[AotRef.TypeNameStringRef];
            }
            if (AotRef.TypeNamespaceStringRef >= 0 && AotRef.TypeNamespaceStringRef < static_cast<int32_t>(DllDataRef.StringTable.size()))
            {
                TypeNamespace = DllDataRef.StringTable[AotRef.TypeNamespaceStringRef];
            }

            // 优先通过 Token 解析 AOT 方法
            if (AotRef.MethodToken != 0)
            {
                void* FuncPtr = AotBridge_.ResolveAotMethodByName(MethodName, TypeName, TypeNamespace);
                if (FuncPtr)
                {
                    uint32_t Table = AotRef.MethodToken >> 24;
                    if (Table == 0x06)
                    {
                        int32_t MethodIndex = static_cast<int32_t>(AotRef.MethodToken & 0x00FFFFFF) - 1;
                        if (MethodIndex >= 0)
                        {
                            FIrCallDispatcher::RegisterAotFunction(MethodIndex,
                                reinterpret_cast<FIrAotFunctionPtr>(FuncPtr));
                        }
                    }
                }
            }
            else
            {
                // 通过名称解析 AOT 方法
                void* FuncPtr = AotBridge_.ResolveAotMethodByName(MethodName, TypeName, TypeNamespace);
                if (FuncPtr)
                {
                    FString FullName = TypeNamespace.empty()
                        ? TypeName + "::" + MethodName
                        : TypeNamespace + "." + TypeName + "::" + MethodName;
                    int32_t MethodIndex = MethodRegistry_.FindByName(FullName);
                    if (MethodIndex >= 0)
                    {
                        FIrCallDispatcher::RegisterAotFunction(MethodIndex,
                            reinterpret_cast<FIrAotFunctionPtr>(FuncPtr));
                    }
                }
            }
        }

        // 扫描方法元数据，注册 Delegate.Combine 和 Delegate.Remove 方法索引 
        // 这两个静态方法需要在 IrpCall 分发前拦截，以支持多播委托链的构建和拆解 
        for (int32_t i = 0; i < MetaMethodReg.GetMethodCount(); ++i)
        {
            FIrRuntimeMethodInfo* MethodInfo = MetaMethodReg.GetRuntimeMethod(i);
            if (MethodInfo == nullptr)
            {
                continue;
            }

            // 仅检查方法名为 Combine 或 Remove 的方法 
            if (MethodInfo->Name != "Combine" && MethodInfo->Name != "Remove")
            {
                continue;
            }

            // 检查声明类型是否为 System.Delegate 或 System.MulticastDelegate 
            if (MethodInfo->DeclaringTypeIndex < 0)
            {
                continue;
            }

            FIrRuntimeTypeInfo* DeclType = MetaTypeReg.GetRuntimeType(MethodInfo->DeclaringTypeIndex);
            if (DeclType == nullptr)
            {
                continue;
            }

            FString TypeFullName = DeclType->Namespace.empty()
                ? DeclType->Name
                : DeclType->Namespace + "." + DeclType->Name;

            if (TypeFullName != "System.Delegate" && TypeFullName != "System.MulticastDelegate")
            {
                continue;
            }

            // 注册到 CallDispatcher 的特殊方法索引集合 
            if (MethodInfo->Name == "Combine")
            {
                FIrCallDispatcher::RegisterDelegateCombine(MethodInfo->MethodDefIndex);
            }
            else // "Remove"
            {
                FIrCallDispatcher::RegisterDelegateRemove(MethodInfo->MethodDefIndex);
            }
        }

        // 扫描 AOT 方法引用，补充注册 Delegate.Combine 和 Delegate.Remove 方法索引 
        // 核心框架方法（如 System.Delegate.Combine）通常作为 AOT 方法被引用， 
        // 可能不在热更新 DLL 的方法定义中，需要从 AotMethodRefs 补充扫描 
        for (int32_t i = 0; i < static_cast<int32_t>(DllDataRef.AotMethodRefs.size()); ++i)
        {
            const FIrpSerializedAotMethodRef& AotRef = DllDataRef.AotMethodRefs[i];

            FString MethodName;
            FString TypeName;
            FString TypeNamespace;
            if (AotRef.MethodNameStringRef >= 0 && AotRef.MethodNameStringRef < static_cast<int32_t>(DllDataRef.StringTable.size()))
            {
                MethodName = DllDataRef.StringTable[AotRef.MethodNameStringRef];
            }
            if (AotRef.TypeNameStringRef >= 0 && AotRef.TypeNameStringRef < static_cast<int32_t>(DllDataRef.StringTable.size()))
            {
                TypeName = DllDataRef.StringTable[AotRef.TypeNameStringRef];
            }
            if (AotRef.TypeNamespaceStringRef >= 0 && AotRef.TypeNamespaceStringRef < static_cast<int32_t>(DllDataRef.StringTable.size()))
            {
                TypeNamespace = DllDataRef.StringTable[AotRef.TypeNamespaceStringRef];
            }

            // 仅检查方法名为 Combine 或 Remove 的 AOT 方法引用 
            if (MethodName != "Combine" && MethodName != "Remove")
            {
                continue;
            }

            // 检查声明类型是否为 System.Delegate 或 System.MulticastDelegate 
            FString TypeFullName = TypeNamespace.empty()
                ? TypeName
                : TypeNamespace + "." + TypeName;

            if (TypeFullName != "System.Delegate" && TypeFullName != "System.MulticastDelegate")
            {
                continue;
            }

            // 解析方法索引：优先通过 Token，其次通过名称查找 
            int32_t MethodIndex = INDEX_NONE;
            if (AotRef.MethodToken != 0)
            {
                uint32_t Table = AotRef.MethodToken >> 24;
                if (Table == 0x06) // MethodDef 表 
                {
                    MethodIndex = static_cast<int32_t>(AotRef.MethodToken & 0x00FFFFFF) - 1;
                }
            }
            else
            {
                FString FullMethodName = TypeNamespace.empty()
                    ? TypeName + "::" + MethodName
                    : TypeNamespace + "." + TypeName + "::" + MethodName;
                MethodIndex = MethodRegistry_.FindByName(FullMethodName);
            }

            if (MethodIndex >= 0)
            {
                if (MethodName == "Combine")
                {
                    FIrCallDispatcher::RegisterDelegateCombine(MethodIndex);
                }
                else // "Remove"
                {
                    FIrCallDispatcher::RegisterDelegateRemove(MethodIndex);
                }
            }
        }

        // 注册虚表和接口映射到调用分发器
        for (int32_t i = 0; i < MetaTypeReg.GetTypeCount(); ++i)
        {
            FIrRuntimeTypeInfo* TypeInfo = MetaTypeReg.GetRuntimeType(i);
            if (!TypeInfo)
            {
                continue;
            }

            // 构建虚表
            if (TypeInfo->VirtualMethodCount > 0)
            {
                TArray<FIrVTableEntry> VTableEntries;
                VTableEntries.resize(TypeInfo->VirtualMethodCount);
                for (int32_t v = 0; v < TypeInfo->VirtualMethodCount; ++v)
                {
                    VTableEntries[v].MethodIndex = INDEX_NONE;
                    VTableEntries[v].FuncPtr = nullptr;
                }

                for (int32_t m = 0; m < static_cast<int32_t>(TypeInfo->MethodIndices.size()); ++m)
                {
                    int32_t MethodIdx = TypeInfo->MethodIndices[m];
                    FIrRuntimeMethodInfo* MethodInfo = MetaMethodReg.GetRuntimeMethod(MethodIdx);
                    if (MethodInfo && MethodInfo->Slot >= 0 && MethodInfo->Slot < TypeInfo->VirtualMethodCount)
                    {
                        FIrVTableEntry& VtEntry = VTableEntries[MethodInfo->Slot];
                        VtEntry.MethodIndex = MethodInfo->MethodDefIndex;
                        if (FIrCallDispatcher::IsAotMethod(MethodInfo->MethodDefIndex))
                        {
                            VtEntry.FuncPtr = FIrCallDispatcher::GetAotFunction(MethodInfo->MethodDefIndex);
                        }
                        else
                        {
                            VtEntry.FuncPtr = nullptr;
                        }
                    }
                }

                FIrCallDispatcher::RegisterVTable(TypeInfo->TypeDefIndex,
                    VTableEntries.data(), static_cast<int32_t>(VTableEntries.size()));
            }

            // 构建接口映射
            if (!TypeInfo->InterfaceIndices.empty())
            {
                TArray<FIrInterfaceMapEntry> IfaceMapEntries;
                for (int32_t ifc = 0; ifc < static_cast<int32_t>(TypeInfo->InterfaceIndices.size()); ++ifc)
                {
                    int32_t InterfaceTypeIdx = TypeInfo->InterfaceIndices[ifc];
                    FIrRuntimeTypeInfo* InterfaceTypeInfo = MetaTypeReg.GetRuntimeType(InterfaceTypeIdx);
                    if (!InterfaceTypeInfo)
                    {
                        continue;
                    }

                    for (int32_t im = 0; im < static_cast<int32_t>(InterfaceTypeInfo->MethodIndices.size()); ++im)
                    {
                        int32_t InterfaceMethodIdx = InterfaceTypeInfo->MethodIndices[im];
                        FIrRuntimeMethodInfo* InterfaceMethodInfo = MetaMethodReg.GetRuntimeMethod(InterfaceMethodIdx);
                        if (!InterfaceMethodInfo)
                        {
                            continue;
                        }

                        FIrInterfaceMapEntry MapEntry;
                        MapEntry.InterfaceTypeIndex = InterfaceTypeIdx;
                        MapEntry.InterfaceMethodIndex = InterfaceMethodInfo->MethodDefIndex;
                        MapEntry.ImplMethodIndex = INDEX_NONE;
                        MapEntry.FuncPtr = nullptr;

                        for (int32_t tm = 0; tm < static_cast<int32_t>(TypeInfo->MethodIndices.size()); ++tm)
                        {
                            int32_t TypeMethodIdx = TypeInfo->MethodIndices[tm];
                            FIrRuntimeMethodInfo* TypeMethodInfo = MetaMethodReg.GetRuntimeMethod(TypeMethodIdx);
                            if (TypeMethodInfo && TypeMethodInfo->Name == InterfaceMethodInfo->Name
                                && TypeMethodInfo->Slot == InterfaceMethodInfo->Slot)
                            {
                                MapEntry.ImplMethodIndex = TypeMethodInfo->MethodDefIndex;
                                if (FIrCallDispatcher::IsAotMethod(TypeMethodInfo->MethodDefIndex))
                                {
                                    MapEntry.FuncPtr = FIrCallDispatcher::GetAotFunction(TypeMethodInfo->MethodDefIndex);
                                }
                                break;
                            }
                        }

                        IfaceMapEntries.push_back(MapEntry);
                    }
                }

                if (!IfaceMapEntries.empty())
                {
                    FIrCallDispatcher::RegisterInterfaceMap(TypeInfo->TypeDefIndex,
                        IfaceMapEntries.data(), static_cast<int32_t>(IfaceMapEntries.size()));
                }
            }
        }

        // 第三步：DHE 补丁
        if (Config_.bEnableDhe)
        {
            if (!DheManager_.LoadHotUpdateDllFromMemory(DllData))
            {
                std::cerr << "[IrRuntime] 警告：DHE 补丁应用失败" << std::endl;
            }
        }

        if (Config_.bVerbose)
        {
            std::cout << "[IrRuntime] 从内存加载热更新 DLL 完成" << std::endl;
        }

        return true;
    }

    bool FIrRuntime::UnloadHotUpdateDll(const FString& ModuleName)
    {
        if (!bInitialized_)
        {
            return false;
        }

        if (Config_.bVerbose)
        {
            std::cout << "[IrRuntime] 卸载热更新模块: " << ModuleName << std::endl;
        }

        // 如果 DHE 启用，先通过 DHE 管理器卸载 
        if (Config_.bEnableDhe)
        {
            if (!DheManager_.UnloadHotUpdateDll(ModuleName))
            {
                std::cerr << "[IrRuntime] 警告：DHE 模块卸载失败: " << ModuleName << std::endl;
            }
        }

        // 通过 DllLoader 卸载模块 
        if (!DllLoader_.UnloadModule(ModuleName))
        {
            std::cerr << "[IrRuntime] 警告：模块卸载失败: " << ModuleName << std::endl;
            return false;
        }

        return true;
    }

    bool FIrRuntime::CallMethod(int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        if (!bInitialized_)
        {
            return false;
        }

        // 检查是否为 AOT 方法 
        if (FIrCallDispatcher::IsAotMethod(MethodIndex))
        {
            // 通过调用分发器调用 AOT 方法 
            int32_t ResultCode = FIrCallDispatcher::DispatchCall(MethodIndex, Args, ArgCount, OutResult);
            return ResultCode == 0;
        }

        // 通过解释器执行 IR 方法 
        int32_t ResultCode = Interpreter_.ExecuteMethod(MethodIndex, Args, ArgCount, OutResult);
        return ResultCode == 0;
    }

    bool FIrRuntime::CallVirtualMethod(void* ObjectPtr, int32_t Slot, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        if (!bInitialized_ || !ObjectPtr)
        {
            return false;
        }

        // 从对象头部获取类型索引 
        FIrRuntimeObjectHeader* Header = FIrObjectAllocator::GetObjectHeader(ObjectPtr);
        if (!Header)
        {
            return false;
        }

        int32_t TypeIndex = Header->TypeDefIndex;

        // 通过调用分发器分发虚方法调用 
        int32_t ResultCode = FIrCallDispatcher::DispatchVirtualCall(TypeIndex, Slot, Args, ArgCount, OutResult);
        return ResultCode == 0;
    }

    void FIrRuntime::RegisterAotMethod(const FString& MethodName, const FString& TypeName, const FString& Namespace, void* FunctionPtr)
    {
        if (!bInitialized_)
        {
            return;
        }

        // 通过 AOT 桥接器注册 
        AotBridge_.RegisterAotMethod(MethodName, TypeName, Namespace, FunctionPtr);

        // 同时注册到调用分发器 
        FIrAotFunctionPtr AotFuncPtr = reinterpret_cast<FIrAotFunctionPtr>(FunctionPtr);

        // 尝试通过方法注册表查找方法索引 
        FString FullName = Namespace.empty()
            ? TypeName + "::" + MethodName
            : Namespace + "." + TypeName + "::" + MethodName;
        int32_t MethodIndex = MethodRegistry_.FindByName(FullName);
        if (MethodIndex >= 0)
        {
            FIrCallDispatcher::RegisterAotFunction(MethodIndex, AotFuncPtr);
        }
    }

    void FIrRuntime::RegisterAotMethodByToken(uint32_t Token, void* FunctionPtr)
    {
        if (!bInitialized_)
        {
            return;
        }

        // 通过 AOT 桥接器按 Token 注册 
        AotBridge_.RegisterAotMethodByToken(Token, FunctionPtr);

        // 同时注册到调用分发器 
        FIrAotFunctionPtr AotFuncPtr = reinterpret_cast<FIrAotFunctionPtr>(FunctionPtr);

        // 从 Token 提取方法索引（MethodDef Token 格式：0x06XXXXXX） 
        uint32_t Table = Token >> 24;
        if (Table == 0x06) // MethodDef 表 
        {
            int32_t MethodIndex = static_cast<int32_t>(Token & 0x00FFFFFF) - 1;
            if (MethodIndex >= 0)
            {
                FIrCallDispatcher::RegisterAotFunction(MethodIndex, AotFuncPtr);
            }
        }
    }

    FIrTypeRegistry& FIrRuntime::GetTypeRegistry()
    {
        return TypeRegistry_;
    }

    const FIrTypeRegistry& FIrRuntime::GetTypeRegistry() const
    {
        return TypeRegistry_;
    }

    FIrMethodRegistry& FIrRuntime::GetMethodRegistry()
    {
        return MethodRegistry_;
    }

    const FIrMethodRegistry& FIrRuntime::GetMethodRegistry() const
    {
        return MethodRegistry_;
    }

    FIrFieldRegistry& FIrRuntime::GetFieldRegistry()
    {
        return FieldRegistry_;
    }

    const FIrFieldRegistry& FIrRuntime::GetFieldRegistry() const
    {
        return FieldRegistry_;
    }

    FIrInterpreter& FIrRuntime::GetInterpreter()
    {
        return Interpreter_;
    }

    const FIrInterpreter& FIrRuntime::GetInterpreter() const
    {
        return Interpreter_;
    }

    FIrAotBridge& FIrRuntime::GetAotBridge()
    {
        return AotBridge_;
    }

    const FIrAotBridge& FIrRuntime::GetAotBridge() const
    {
        return AotBridge_;
    }

    FIrDheManager& FIrRuntime::GetDheManager()
    {
        return DheManager_;
    }

    const FIrDheManager& FIrRuntime::GetDheManager() const
    {
        return DheManager_;
    }

    FIrVTablePatcher& FIrRuntime::GetVTablePatcher()
    {
        return VTablePatcher_;
    }

    const FIrVTablePatcher& FIrRuntime::GetVTablePatcher() const
    {
        return VTablePatcher_;
    }

    FIrGCIntegration& FIrRuntime::GetGCIntegration()
    {
        return GCIntegration_;
    }

    const FIrGCIntegration& FIrRuntime::GetGCIntegration() const
    {
        return GCIntegration_;
    }

    FIrObjectAllocator& FIrRuntime::GetObjectAllocator()
    {
        return ObjectAllocator_;
    }

    const FIrObjectAllocator& FIrRuntime::GetObjectAllocator() const
    {
        return ObjectAllocator_;
    }

    bool FIrRuntime::IsInitialized() const
    {
        return bInitialized_;
    }

    int32_t FIrRuntime::GetLoadedModuleCount() const
    {
        // 通过 DllLoader 获取已加载模块数量 
        // FIrDllLoader 没有直接的 GetCount 方法，遍历统计 
        int32_t Count = 0;
        // 由于 DllLoader 没有提供遍历接口，使用 DHE 管理器的模块数量 
        if (Config_.bEnableDhe)
        {
            Count = DheManager_.GetLoadedModuleCount();
        }
        return Count;
    }

} // namespace ir2cpp_runtime
