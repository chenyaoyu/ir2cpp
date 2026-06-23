#include "ir2cpp_runtime/DheManager.h"
#include "ir2cpp_runtime/IrDeserializer.h"
#include "ir2cpp_runtime/MetadataLoader.h"
#include "ir2cpp_runtime/CallDispatcher.h"
#include "ir2cpp_runtime/Interpreter.h"
#include "ir2cpp_runtime/VersionChecker.h"
#include "ir2cpp_runtime/DllLoader.h"
#include "ir2cpp_runtime/VTablePatcher.h"
#include <chrono>
#include <cstring>
#include <cctype>

namespace ir2cpp_runtime
{

    /**
     * 从方法签名字符串推断参数数量
     * 签名格式如 "System.Int32,System.String"，参数类型以逗号分隔
     * 处理泛型类型中尖括号内的逗号（如 Dictionary<int, string>），避免误计
     * @param SignatureString 方法签名字符串
     * @return 参数数量（空字符串返回0，否则返回逗号数+1）
     */
    static int32_t InferParamCountFromSignature(const FString& SignatureString)
    {
        // 去除首尾空白字符
        size_t Start = 0;
        size_t End = SignatureString.size();
        while (Start < End && std::isspace(static_cast<unsigned char>(SignatureString[Start])))
        {
            ++Start;
        }
        while (End > Start && std::isspace(static_cast<unsigned char>(SignatureString[End - 1])))
        {
            --End;
        }

        // 空字符串视为0个参数
        if (Start >= End)
        {
            return 0;
        }

        // 统计尖括号深度为0时的逗号数量，避免误计泛型参数分隔符
        int32_t CommaCount = 0;
        int32_t AngleDepth = 0;
        for (size_t i = Start; i < End; ++i)
        {
            char Ch = SignatureString[i];
            if (Ch == '<')
            {
                ++AngleDepth;
            }
            else if (Ch == '>')
            {
                if (AngleDepth > 0)
                {
                    --AngleDepth;
                }
            }
            else if (Ch == ',' && AngleDepth == 0)
            {
                ++CommaCount;
            }
        }

        // 逗号数+1即为参数数量
        return CommaCount + 1;
    }

    /**
     * 从AOT方法Token提取方法索引
     * MethodDef Token格式：0x06XXXXXX，提取低24位并减1得到0基索引
     * 非MethodDef表Token直接使用原始值
     * @param MethodToken AOT方法的MetadataToken
     * @return 方法索引，Token为0时返回INDEX_NONE表示无效引用
     */
    static int32_t ExtractAotMethodIndexFromToken(uint32_t MethodToken)
    {
        // Token为0表示无效引用，调用方应跳过
        if (MethodToken == 0)
        {
            return INDEX_NONE;
        }

        // MethodDef表Token高8位为0x06
        uint32_t Table = MethodToken >> 24;
        if (Table == 0x06)
        {
            // 低24位为行号（1基），减1转换为0基索引
            return static_cast<int32_t>((MethodToken & 0x00FFFFFF) - 1);
        }

        // 非MethodDef表Token，直接使用原始值
        return static_cast<int32_t>(MethodToken);
    }

    bool FIrDheManager::Initialize()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (bInitialized_)
        {
            return true;
        }

        // 清空所有DHE数据
        ReplacementMap_.clear();
        AddedMethods_.clear();
        LoadedModules_.clear();
        AotSignatureHash_ = 0;

        bInitialized_ = true;
        return true;
    }

    void FIrDheManager::Shutdown()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (!bInitialized_)
        {
            return;
        }

        // 恢复所有被替换的AOT方法
        // 遍历替换映射，移除CallDispatcher中注册的DHE替换
        for (const auto& Pair : ReplacementMap_)
        {
            // 从CallDispatcher中注销DHE替换，恢复原始AOT方法路由
            FIrCallDispatcher::UnregisterDheReplacement(Pair.first);
        }

        // 清空所有DHE数据
        ReplacementMap_.clear();
        AddedMethods_.clear();
        LoadedModules_.clear();

        bInitialized_ = false;
    }

    bool FIrDheManager::LoadHotUpdateDll(const FString& DllPath)
    {
        // 通过DllLoader加载DLL文件
        FIrDllLoader Loader;
        TArray<uint8_t> DllData;
        if (!Loader.LoadFromFile(DllPath))
        {
            return false;
        }

        // 获取加载的模块数据
        // 从路径中提取模块名
        FString ModuleName = std::filesystem::path(DllPath).stem().string();

        FIrLoadedModule* LoadedModule = Loader.GetLoadedModule(ModuleName);
        if (LoadedModule == nullptr)
        {
            return false;
        }

        return LoadHotUpdateDllInternal(LoadedModule->Data, ModuleName);
    }

    bool FIrDheManager::LoadHotUpdateDllFromMemory(const TArray<uint8_t>& DllData)
    {
        // 从内存加载时，先反序列化获取模块名
        FIrRuntimeDllData TempDllData;
        if (!FIrDeserializer::Deserialize(DllData, TempDllData))
        {
            return false;
        }

        // 尝试从字符串表获取程序集名称作为模块名
        // 如果无法获取，使用默认名称
        FString ModuleName = "HotUpdateModule";
        if (!TempDllData.StringTable.empty())
        {
            // 通常第一个字符串或特定位置存储程序集名
            // 这里使用简单的启发式方法
            for (const auto& Str : TempDllData.StringTable)
            {
                if (!Str.empty() && Str.find('.') != FString::npos && Str.find("::") == FString::npos)
                {
                    // 看起来像程序集名的字符串
                    ModuleName = Str;
                    break;
                }
            }
        }

        return LoadHotUpdateDllInternal(DllData, ModuleName);
    }

    bool FIrDheManager::UnloadHotUpdateDll(const FString& ModuleName)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        // 查找模块信息
        auto ModuleIt = LoadedModules_.find(ModuleName);
        if (ModuleIt == LoadedModules_.end())
        {
            return false;
        }

        // 恢复被替换的AOT方法
        // 遍历替换映射，仅移除属于此模块的替换记录
        for (auto It = ReplacementMap_.begin(); It != ReplacementMap_.end(); )
        {
            // 检查替换条目是否属于此模块
            if (It->second.ModuleName == ModuleName)
            {
                // 从CallDispatcher中注销DHE替换，恢复原始AOT方法路由
                FIrCallDispatcher::UnregisterDheReplacement(It->first);

                // 如果VTablePatcher可用，恢复被修补的虚表槽位
                if (VTablePatcher_ != nullptr)
                {
                    // 查找此AOT方法对应的虚表修补记录
                    auto PatchIt = DheVTablePatchMap_.find(It->first);
                    if (PatchIt != DheVTablePatchMap_.end())
                    {
                        const FDheVTablePatchInfo& PatchInfo = PatchIt->second;
                        if (PatchInfo.ClassPtr != nullptr && PatchInfo.Slot >= 0)
                        {
                            // 恢复接口映射表修补
                            // 遍历所有已修补的接口索引，逐一恢复接口映射槽位
                            for (int32_t InterfaceIdx : PatchInfo.PatchedInterfaceIndices)
                            {
                                VTablePatcher_->RestoreInterfaceMapSlot(
                                    PatchInfo.ClassPtr, InterfaceIdx, PatchInfo.Slot);
                            }

                            // 恢复虚表槽位
                            VTablePatcher_->RestoreVTableSlot(PatchInfo.ClassPtr, PatchInfo.Slot);
                        }
                        DheVTablePatchMap_.erase(PatchIt);
                    }
                }

                It = ReplacementMap_.erase(It);
            }
            else
            {
                ++It;
            }
        }

        // 仅移除属于此模块的新增方法记录
        for (auto It = AddedMethods_.begin(); It != AddedMethods_.end(); )
        {
            if (It->second == ModuleName)
            {
                It = AddedMethods_.erase(It);
            }
            else
            {
                ++It;
            }
        }

        // 移除模块信息
        LoadedModules_.erase(ModuleIt);

        return true;
    }

    bool FIrDheManager::ReplaceMethod(int32_t AotMethodIndex, int32_t IrMethodIndex, const FString& ModuleName)
    {
        if (AotMethodIndex < 0 || IrMethodIndex < 0)
        {
            return false;
        }

        std::lock_guard<std::mutex> Lock(Mutex_);

        return ReplaceMethodInternal(AotMethodIndex, IrMethodIndex, ModuleName);
    }

    bool FIrDheManager::ReplaceMethodInternal(int32_t AotMethodIndex, int32_t IrMethodIndex, const FString& ModuleName)
    {
        // 记录替换映射（含模块名称）
        ReplacementMap_[AotMethodIndex] = FIrDheReplacementEntry(IrMethodIndex, ModuleName);

        // 更新方法注册表中的方法标志
        // 将AOT方法标记为已替换，使其在调用时重定向到IR解释器
        // 这通过在CallDispatcher中移除AOT函数指针来实现
        // 当CallDispatcher::DispatchCall发现方法不在AOT函数表中时，
        // 会委托给解释器执行，而解释器会通过替换映射找到正确的IR方法

        // 向CallDispatcher注册DHE替换，使其优先路由到替换后的IR方法
        FIrInterpreter* Interpreter = FIrCallDispatcher::GetInterpreter();
        if (Interpreter != nullptr)
        {
            FIrMethodEntry* Entry = Interpreter->FindMethodEntry(IrMethodIndex);
            if (Entry != nullptr)
            {
                // 仅传递DispatchCall所需的最小字段，避免存储完整FIrMethodEntry导致悬垂指针风险
                FIrCallDispatcher::RegisterDheReplacement(AotMethodIndex, Entry->MethodDefIndex, Entry->bIsAot);
            }
        }

        return true;
    }

    bool FIrDheManager::RestoreMethod(int32_t AotMethodIndex)
    {
        if (AotMethodIndex < 0)
        {
            return false;
        }

        std::lock_guard<std::mutex> Lock(Mutex_);

        // 检查该方法是否已被替换
        auto It = ReplacementMap_.find(AotMethodIndex);
        if (It == ReplacementMap_.end())
        {
            return false;
        }

        // 从替换映射中移除
        ReplacementMap_.erase(It);

        // 从CallDispatcher中注销DHE替换，恢复原始AOT方法路由
        FIrCallDispatcher::UnregisterDheReplacement(AotMethodIndex);

        return true;
    }

    bool FIrDheManager::AddMethod(int32_t TypeIndex, int32_t IrMethodIndex, const FString& ModuleName)
    {
        if (TypeIndex < 0 || IrMethodIndex < 0)
        {
            return false;
        }

        std::lock_guard<std::mutex> Lock(Mutex_);

        return AddMethodInternal(TypeIndex, IrMethodIndex, ModuleName);
    }

    bool FIrDheManager::AddMethodInternal(int32_t TypeIndex, int32_t IrMethodIndex, const FString& ModuleName)
    {
        // 记录新增方法（含模块名称）
        AddedMethods_[IrMethodIndex] = ModuleName;

        // 新增方法已通过MetadataLoader注册到方法注册表
        // 这里只需将其标记为新增方法，以便运行时识别

        return true;
    }

    bool FIrDheManager::IsMethodReplaced(int32_t MethodIndex)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        return ReplacementMap_.find(MethodIndex) != ReplacementMap_.end();
    }

    bool FIrDheManager::IsMethodAdded(int32_t MethodIndex)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        return AddedMethods_.find(MethodIndex) != AddedMethods_.end();
    }

    int32_t FIrDheManager::GetReplacementMethod(int32_t AotMethodIndex)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = ReplacementMap_.find(AotMethodIndex);
        if (It != ReplacementMap_.end())
        {
            return It->second.IrMethodIndex;
        }

        return INDEX_NONE;
    }

    bool FIrDheManager::CheckVersion(const FString& DllPath)
    {
        // 通过DllLoader加载DLL文件头进行版本校验
        FIrDllLoader Loader;
        TArray<uint8_t> DllData;
        if (!Loader.LoadFromFile(DllPath))
        {
            return false;
        }

        FString ModuleName = std::filesystem::path(DllPath).stem().string();
        FIrLoadedModule* LoadedModule = Loader.GetLoadedModule(ModuleName);
        if (LoadedModule == nullptr)
        {
            return false;
        }

        // 反序列化获取DLL头
        FIrRuntimeDllData TempDllData;
        if (!FIrDeserializer::Deserialize(LoadedModule->Data, TempDllData))
        {
            return false;
        }

        if (TempDllData.Header.empty())
        {
            return false;
        }

        // 使用VersionChecker校验兼容性
        FIrVersionChecker Checker;
        Checker.SetAotSignatureHash(AotSignatureHash_);

        return Checker.VerifyDllCompatibility(TempDllData.Header[0]);
    }

    uint64_t FIrDheManager::GetAotSignatureHash()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return AotSignatureHash_;
    }

    void FIrDheManager::SetAotSignatureHash(uint64_t Hash)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        AotSignatureHash_ = Hash;
    }

    int32_t FIrDheManager::GetLoadedModuleCount() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return static_cast<int32_t>(LoadedModules_.size());
    }

    const FIrDheModuleInfo* FIrDheManager::GetModuleInfo(const FString& ModuleName)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        auto It = LoadedModules_.find(ModuleName);
        if (It != LoadedModules_.end())
        {
            return &It->second;
        }

        return nullptr;
    }

    bool FIrDheManager::LoadHotUpdateDllInternal(const TArray<uint8_t>& DllData, const FString& ModuleName)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        // 检查是否已加载
        if (LoadedModules_.find(ModuleName) != LoadedModules_.end())
        {
            return false;
        }

        // 步骤1：反序列化DLL数据
        FIrRuntimeDllData ParsedDllData;
        if (!FIrDeserializer::Deserialize(DllData, ParsedDllData))
        {
            return false;
        }

        // 步骤2：版本校验
        if (!ParsedDllData.Header.empty())
        {
            const FIrpDllHeader& Header = ParsedDllData.Header[0];

            // 检查是否为DHE模式DLL
            if (Header.DheFlag == 0)
            {
                // 纯解释模式DLL，不需要DHE处理
                // 但仍然可以加载
            }

            // 校验AOT签名哈希
            if (AotSignatureHash_ != 0 && Header.AotSignatureHash != 0)
            {
                if (AotSignatureHash_ != Header.AotSignatureHash)
                {
                    // AOT签名不匹配，热更新DLL与当前AOT构建不兼容
                    return false;
                }
            }
        }

        // 步骤3：通过MetadataLoader注册所有类型/方法/字段
        FIrMetadataLoader MetadataLoader;
        if (!MetadataLoader.LoadFromDll(DllData))
        {
            return false;
        }

        // 步骤4：构建模块信息
        FIrDheModuleInfo ModuleInfo;
        ModuleInfo.ModuleName = ModuleName;
        ModuleInfo.TypeCount = static_cast<int32_t>(ParsedDllData.TypeDefs.size());
        ModuleInfo.MethodCount = static_cast<int32_t>(ParsedDllData.MethodDefs.size());
        ModuleInfo.FieldCount = static_cast<int32_t>(ParsedDllData.FieldDefs.size());
        ModuleInfo.ReplacedMethodCount = 0;
        ModuleInfo.AddedMethodCount = 0;
        ModuleInfo.AotSignatureHash = ParsedDllData.Header.empty() ? 0 :
            ParsedDllData.Header[0].AotSignatureHash;

        // 记录加载时间戳
        auto Now = std::chrono::system_clock::now();
        auto Duration = Now.time_since_epoch();
        ModuleInfo.LoadTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(Duration).count();

        // 步骤5：应用DHE补丁（方法替换和新增）
        ApplyDhePatches(ParsedDllData, ModuleInfo);

        // 步骤6：注册模块信息
        LoadedModules_[ModuleName] = ModuleInfo;

        return true;
    }

    void FIrDheManager::ApplyDhePatches(const FIrRuntimeDllData& DllData, FIrDheModuleInfo& ModuleInfo)
    {
        // 获取模块名称，用于记录方法归属
        const FString& ModuleName = ModuleInfo.ModuleName;

        // 遍历所有方法定义，应用DHE替换和新增
        for (int32_t i = 0; i < static_cast<int32_t>(DllData.MethodDefs.size()); ++i)
        {
            const FIrpSerializedMethodDef& MethodDef = DllData.MethodDefs[i];

            // 处理DHE替换方法
            if (MethodDef.bIsDheReplaced)
            {
                // 查找此方法对应的AOT方法索引
                // 通过方法名和声明类型在已有方法注册表中查找
                // 方法名从字符串表获取
                FString MethodName;
                if (MethodDef.NameStringRef >= 0 &&
                    MethodDef.NameStringRef < static_cast<int32_t>(DllData.StringTable.size()))
                {
                    MethodName = DllData.StringTable[MethodDef.NameStringRef];
                }

                // 获取声明类型名称和命名空间，用于精确匹配AOT方法引用
                // 声明类型索引可能为-1或越界，需要边界检查
                FString TypeName;
                FString TypeNamespace;
                bool bHasTypeInfo = false;
                if (MethodDef.DeclaringTypeIndex >= 0 &&
                    MethodDef.DeclaringTypeIndex < static_cast<int32_t>(DllData.TypeDefs.size()))
                {
                    const FIrpSerializedTypeDef& DeclaringType = DllData.TypeDefs[MethodDef.DeclaringTypeIndex];
                    if (DeclaringType.NameStringRef >= 0 &&
                        DeclaringType.NameStringRef < static_cast<int32_t>(DllData.StringTable.size()))
                    {
                        TypeName = DllData.StringTable[DeclaringType.NameStringRef];
                        bHasTypeInfo = true;
                    }
                    if (DeclaringType.NamespaceStringRef >= 0 &&
                        DeclaringType.NamespaceStringRef < static_cast<int32_t>(DllData.StringTable.size()))
                    {
                        TypeNamespace = DllData.StringTable[DeclaringType.NamespaceStringRef];
                    }
                }

                // 从方法标志中提取bIsStatic和bIsVirtual标志位
                // 对应CLR MethodAttributes：mdStatic=0x0010，mdVirtual=0x0040
                const uint16_t MethodAttr_Static = 0x0010;
                const uint16_t MethodAttr_Virtual = 0x0040;
                bool bMethodIsStatic = (MethodDef.Flags & MethodAttr_Static) != 0;
                bool bMethodIsVirtual = (MethodDef.Flags & MethodAttr_Virtual) != 0;

                // 对于DHE替换方法，IrCodeOffset指向IR代码体
                // AOT方法索引需要通过AOT方法桥接信息查找
                // 这里使用方法定义索引作为IR方法索引
                int32_t IrMethodIndex = i;

                // 查找AOT方法索引
                // 通过AOT方法桥接信息进行多级匹配，避免命中重载方法中的错误项：
                // 1. 方法名匹配
                // 2. 声明类型名匹配（若本地具有类型信息）
                // 3. 声明类型命名空间匹配
                // 4. 方法标志匹配（bIsStatic、bIsVirtual）
                // 5. 参数数量匹配（通过MethodSignatureRef推断AOT侧参数数量，
                //    与MethodDef.ParamCount比对，用于区分重载方法）
                int32_t AotMethodIndex = INDEX_NONE;

                // 第一遍：使用全字段精确匹配查找AOT方法引用（含参数数量比对）
                // 此遍通过参数数量过滤重载方法，是最精确的匹配方式
                for (int32_t a = 0; a < static_cast<int32_t>(DllData.AotMethodRefs.size()); ++a)
                {
                    const FIrpSerializedAotMethodRef& AotRef = DllData.AotMethodRefs[a];

                    // 边界检查：方法名字符串引用必须有效
                    if (AotRef.MethodNameStringRef < 0 ||
                        AotRef.MethodNameStringRef >= static_cast<int32_t>(DllData.StringTable.size()))
                    {
                        continue;
                    }

                    // 条件1：方法名必须匹配
                    if (DllData.StringTable[AotRef.MethodNameStringRef] != MethodName)
                    {
                        continue;
                    }

                    // 条件2和3：声明类型名和命名空间必须匹配（仅当本地具有类型信息时）
                    if (bHasTypeInfo)
                    {
                        if (AotRef.TypeNameStringRef < 0 ||
                            AotRef.TypeNameStringRef >= static_cast<int32_t>(DllData.StringTable.size()))
                        {
                            // AOT引用缺少类型名信息，无法精确匹配，跳过
                            continue;
                        }
                        if (DllData.StringTable[AotRef.TypeNameStringRef] != TypeName)
                        {
                            continue;
                        }

                        if (AotRef.TypeNamespaceStringRef < 0 ||
                            AotRef.TypeNamespaceStringRef >= static_cast<int32_t>(DllData.StringTable.size()))
                        {
                            // AOT引用缺少命名空间信息，视为不匹配
                            continue;
                        }
                        if (DllData.StringTable[AotRef.TypeNamespaceStringRef] != TypeNamespace)
                        {
                            continue;
                        }
                    }

                    // 条件4：方法标志必须匹配（bIsStatic、bIsVirtual）
                    if (AotRef.bIsStatic != (bMethodIsStatic ? 1 : 0) ||
                        AotRef.bIsVirtual != (bMethodIsVirtual ? 1 : 0))
                    {
                        continue;
                    }

                    // 条件5：参数数量必须匹配（仅当AOT引用具有有效签名引用时）
                    // 通过解析MethodSignatureRef字符串推断AOT方法参数数量，
                    // 与MethodDef.ParamCount比对，用于区分重载方法
                    if (AotRef.MethodSignatureRef >= 0 &&
                        AotRef.MethodSignatureRef < static_cast<int32_t>(DllData.StringTable.size()))
                    {
                        const FString& AotSignature = DllData.StringTable[AotRef.MethodSignatureRef];
                        int32_t AotParamCount = InferParamCountFromSignature(AotSignature);
                        if (AotParamCount != MethodDef.ParamCount)
                        {
                            // 参数数量不匹配，跳过此AOT引用（可能是同名的其他重载）
                            continue;
                        }
                    }

                    // 所有条件均满足，找到匹配的AOT方法引用
                    // 从Token提取方法行索引（MethodDef Token格式：0x06XXXXXX）
                    // 与CallDispatcher::RegisterAotFunction使用的编码一致
                    // Token为0表示无效引用，跳过此AOT方法
                    int32_t ExtractedIndex = ExtractAotMethodIndexFromToken(AotRef.MethodToken);
                    if (ExtractedIndex == INDEX_NONE)
                    {
                        // 无效Token（MethodToken==0），跳过此AOT方法引用
                        continue;
                    }
                    AotMethodIndex = ExtractedIndex;
                    break;
                }

                // 第二遍：若精确匹配未命中，回退为方法名+类型名+命名空间匹配
                // 此遍不比较参数数量，适用于AOT引用缺少签名信息的场景
                if (AotMethodIndex == INDEX_NONE)
                {
                    for (int32_t a = 0; a < static_cast<int32_t>(DllData.AotMethodRefs.size()); ++a)
                    {
                        const FIrpSerializedAotMethodRef& AotRef = DllData.AotMethodRefs[a];

                        // 边界检查：方法名字符串引用必须有效
                        if (AotRef.MethodNameStringRef < 0 ||
                            AotRef.MethodNameStringRef >= static_cast<int32_t>(DllData.StringTable.size()))
                        {
                            continue;
                        }

                        // 条件1：方法名必须匹配
                        if (DllData.StringTable[AotRef.MethodNameStringRef] != MethodName)
                        {
                            continue;
                        }

                        // 条件2和3：声明类型名和命名空间必须匹配（仅当本地具有类型信息时）
                        if (bHasTypeInfo)
                        {
                            if (AotRef.TypeNameStringRef < 0 ||
                                AotRef.TypeNameStringRef >= static_cast<int32_t>(DllData.StringTable.size()))
                            {
                                continue;
                            }
                            if (DllData.StringTable[AotRef.TypeNameStringRef] != TypeName)
                            {
                                continue;
                            }

                            if (AotRef.TypeNamespaceStringRef < 0 ||
                                AotRef.TypeNamespaceStringRef >= static_cast<int32_t>(DllData.StringTable.size()))
                            {
                                continue;
                            }
                            if (DllData.StringTable[AotRef.TypeNamespaceStringRef] != TypeNamespace)
                            {
                                continue;
                            }
                        }

                        // 找到匹配的AOT方法引用
                        // 从Token提取方法行索引，Token为0表示无效引用，跳过
                        int32_t ExtractedIndex = ExtractAotMethodIndexFromToken(AotRef.MethodToken);
                        if (ExtractedIndex == INDEX_NONE)
                        {
                            // 无效Token（MethodToken==0），跳过此AOT方法引用
                            continue;
                        }
                        AotMethodIndex = ExtractedIndex;
                        break;
                    }
                }

                // 第三遍：若仍未命中，最后回退为方法名匹配以保持向后兼容
                // 警告：仅方法名匹配可能命中重载方法中的错误项，仅作为最后兜底策略
                if (AotMethodIndex == INDEX_NONE)
                {
                    for (int32_t a = 0; a < static_cast<int32_t>(DllData.AotMethodRefs.size()); ++a)
                    {
                        const FIrpSerializedAotMethodRef& AotRef = DllData.AotMethodRefs[a];
                        if (AotRef.MethodNameStringRef >= 0 &&
                            AotRef.MethodNameStringRef < static_cast<int32_t>(DllData.StringTable.size()))
                        {
                            if (DllData.StringTable[AotRef.MethodNameStringRef] == MethodName)
                            {
                                // 找到匹配的AOT方法引用
                                // 从Token提取方法行索引，Token为0表示无效引用，跳过
                                int32_t ExtractedIndex = ExtractAotMethodIndexFromToken(AotRef.MethodToken);
                                if (ExtractedIndex == INDEX_NONE)
                                {
                                    // 无效Token（MethodToken==0），跳过此AOT方法引用
                                    continue;
                                }
                                AotMethodIndex = ExtractedIndex;
                                break;
                            }
                        }
                    }
                }

                if (AotMethodIndex != INDEX_NONE)
                {
                    // 通过内部无锁方法执行替换，避免重复加锁
                    if (ReplaceMethodInternal(AotMethodIndex, IrMethodIndex, ModuleName))
                    {
                        ModuleInfo.ReplacedMethodCount++;
                    }

                    // 如果方法是虚方法且VTablePatcher可用，修补Il2CppClass虚表
                    if (MethodDef.Slot >= 0 && VTablePatcher_ != nullptr)
                    {
                        FIrInterpreter* Interpreter = FIrCallDispatcher::GetInterpreter();
                        if (Interpreter != nullptr)
                        {
                            // 查找声明类型的Il2CppClass指针
                            FIrTypeEntry* TypeEntry = Interpreter->FindTypeEntry(MethodDef.DeclaringTypeIndex);
                            if (TypeEntry != nullptr && TypeEntry->VTablePtr != nullptr)
                            {
                                // 修补虚表槽位，将AOT虚方法重定向到IR解释器
                                bool bPatched = VTablePatcher_->PatchVTableSlot(
                                    TypeEntry->VTablePtr, MethodDef.Slot, IrMethodIndex);

                                if (bPatched)
                                {
                                    // 记录虚表修补信息（含模块名称），用于卸载时恢复
                                    FDheVTablePatchInfo PatchInfo;
                                    PatchInfo.ClassPtr = TypeEntry->VTablePtr;
                                    PatchInfo.Slot = MethodDef.Slot;
                                    PatchInfo.AotMethodIndex = AotMethodIndex;
                                    PatchInfo.ModuleName = ModuleName;

                                    // TODO: 当前使用MethodDef.Slot作为接口方法索引进行接口映射修补，
                                    // 这适用于隐式接口实现（接口方法与实现方法共享同一虚表槽位）。
                                    // 对于显式接口实现（explicit interface implementation），
                                    // 接口方法索引可能与虚表槽位不同，需要更精确的接口映射检测。
                                    // 后续可通过解析元数据中的InterfaceImpl表和MethodSemantics表
                                    // 获取精确的接口方法到实现方法的映射关系。

                                    // 如果类型实现了接口，同时修补接口映射表
                                    // 确保AOT代码通过接口调用时也能重定向到IR解释器
                                    if (!TypeEntry->InterfaceIndices.empty())
                                    {
                                        for (int32_t InterfaceIdx : TypeEntry->InterfaceIndices)
                                        {
                                            // 尝试修补接口映射表中的对应槽位
                                            // 使用MethodDef.Slot作为接口方法索引，
                                            // 适用于隐式接口实现场景
                                            bool bInterfacePatched = VTablePatcher_->PatchInterfaceMapSlot(
                                                TypeEntry->VTablePtr, InterfaceIdx,
                                                MethodDef.Slot, IrMethodIndex);

                                            if (bInterfacePatched)
                                            {
                                                // 记录已修补的接口索引，用于卸载时恢复
                                                PatchInfo.PatchedInterfaceIndices.push_back(InterfaceIdx);
                                            }
                                        }
                                    }

                                    DheVTablePatchMap_[AotMethodIndex] = PatchInfo;
                                }
                            }
                        }
                    }
                }
            }

            // 处理DHE新增方法
            if (MethodDef.bIsDheAdded)
            {
                // 通过内部无锁方法添加新方法，避免重复加锁
                if (AddMethodInternal(MethodDef.DeclaringTypeIndex, i, ModuleName))
                {
                    ModuleInfo.AddedMethodCount++;
                }
            }
        }
    }

    void FIrDheManager::SetVTablePatcher(FIrVTablePatcher* Patcher)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        VTablePatcher_ = Patcher;
    }

    FIrVTablePatcher* FIrDheManager::GetVTablePatcher() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return VTablePatcher_;
    }

} // namespace ir2cpp_runtime
