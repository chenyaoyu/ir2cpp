#include "Ir2CppModule.h"
#include "Ir2CppCommands.h"
#include "SIr2CppPanel.h"
#include "ToolMenus.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Framework/Commands/UICommandList.h"
#include "Interfaces/IPluginManager.h"
#include "EditorStyle.h"

// 编译管线头文件
#include "ClangParser.h"
#include "AstVisitor.h"
#include "TypeExtractor.h"
#include "FieldExtractor.h"
#include "MethodExtractor.h"
#include "IrGenerator.h"
#include "IrTransform.h"
#include "IrOptimizer.h"
#include "DllPackager.h"
#include "IrMetadata.h"
#include "IrMethod.h"
#include "VersionSigner.h"

#define LOCTEXT_NAMESPACE "FIr2CppModule"

/** 面板 Tab 标识 */
static const FName Ir2CppTabName("Ir2CppTab");

/** 模块 Tab 工厂指针 */
static TSharedPtr<SDockTab> Ir2CppTabPtr;

/**
 * 模块启动
 * 注册菜单、命令和 Tab
 */
void FIr2CppModule::StartupModule()
{
    FIr2CppCommands::Register();

    RegisterCommands();
    RegisterMenus();

    /* 注册 Tab Spawner，用于创建 Ir2Cpp 面板 */
    FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
        Ir2CppTabName,
        FOnSpawnTab::CreateLambda([](const FSpawnTabArgs& SpawnTabArgs) -> TSharedRef<SDockTab>
        {
            TSharedRef<SDockTab> SpawnedTab = SNew(SDockTab)
                .TabRole(ETabRole::NomadTab)
                [
                    SNew(SIr2CppPanel)
                ];

            Ir2CppTabPtr = SpawnedTab;
            return SpawnedTab;
        })
    )
    .SetDisplayName(LOCTEXT("TabTitle", "Ir2Cpp Hot Update"))
    .SetTooltipText(LOCTEXT("TabTooltip", "Open the Ir2Cpp hot update compiler panel"));
}

/**
 * 模块关闭
 * 注销菜单、命令和 Tab
 */
void FIr2CppModule::ShutdownModule()
{
    FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(Ir2CppTabName);

    UToolMenus::UnRegisterStartupCallback(this);
    UToolMenus::UnregisterOwner(this);

    FIr2CppCommands::Unregister();
}

/**
 * 获取模块单例
 */
FIr2CppModule& FIr2CppModule::Get()
{
    return FModuleManager::GetModuleChecked<FIr2CppModule>("Ir2Cpp");
}

/**
 * 触发编译（指定模块路径列表）
 * 创建编译管线：ClangParser → AstVisitor → TypeExtractor → MethodExtractor → IrGenerator → IrTransform → IrOptimizer → DllPackager
 */
bool FIr2CppModule::CompileModules(const TArray<FString>& ModulePaths)
{
    CompileLog.Empty();

    if (ModulePaths.Num() == 0)
    {
        CompileLog.Add(TEXT("[Error] 未指定任何模块路径 "));
        return false;
    }

    /* 获取插件基础路径 */
    TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Ir2Cpp"));
    FString PluginBaseDir = Plugin.IsValid() ? Plugin->GetBaseDir() : FPaths::ProjectDir();

    /* 遍历每个模块路径，执行编译管线 */
    for (const FString& ModulePath : ModulePaths)
    {
        CompileLog.Add(FString::Printf(TEXT("[Info] 开始编译模块: %s "), *ModulePath));

        /* ---- 第 1 步：ClangParser 解析 C++ 源码为 AST ---- */
        FClangParserConfig ParserConfig;
        ParserConfig.SourceFiles.Add(ModulePath);
        ParserConfig.IncludePaths.Add(FPaths::Combine(PluginBaseDir, TEXT("Source")));
        ParserConfig.bVerboseLogging = true;

        FIrClangParser Parser;
        if (!Parser.Initialize(ParserConfig))
        {
            CompileLog.Add(TEXT("[Error] ClangParser 初始化失败 "));
            continue;
        }
        if (!Parser.ParseAll())
        {
            const TArray<FString>& ParseErrors = Parser.GetErrors();
            for (const FString& Err : ParseErrors)
            {
                CompileLog.Add(FString::Printf(TEXT("[Error] 解析错误: %s "), *Err));
            }
            Parser.Shutdown();
            continue;
        }

        const FAstData& AstData = Parser.GetAstData();
        CompileLog.Add(TEXT("[Info] ClangParser 解析完成 "));

        /* ---- 第 2 步：TypeExtractor 从 AST 提取类型定义 ---- */
        FIrTypeExtractor TypeExtractor;
        TArray<FIrpTypeDefinition> TypeDefs;
        if (!TypeExtractor.Extract(AstData, TypeDefs))
        {
            const TArray<FString>& TypeErrors = TypeExtractor.GetErrors();
            for (const FString& Err : TypeErrors)
            {
                CompileLog.Add(FString::Printf(TEXT("[Error] 类型提取错误: %s "), *Err));
            }
            Parser.Shutdown();
            continue;
        }
        CompileLog.Add(FString::Printf(TEXT("[Info] TypeExtractor 提取 %d 个类型定义 "), TypeDefs.Num()));

        /* ---- 第 2.5 步：FieldExtractor 从 AST 提取字段定义 ---- */
        /* 构建字符串表：从 AST 类名、方法名、字段名中提取 */
        TArray<FString> EarlyStringTable;
        for (const FAstClassInfo& ClassInfo : AstData.Classes)
        {
            EarlyStringTable.Add(ClassInfo.ClassName);
            EarlyStringTable.Add(ClassInfo.Namespace);
            EarlyStringTable.Add(ClassInfo.ParentClassName);
            for (const FAstMethodInfo& MethodInfo : ClassInfo.Methods)
            {
                EarlyStringTable.Add(MethodInfo.MethodName);
                EarlyStringTable.Add(MethodInfo.ReturnType);
            }
            for (const FAstFieldInfo& FieldInfo : ClassInfo.Fields)
            {
                EarlyStringTable.Add(FieldInfo.FieldName);
                EarlyStringTable.Add(FieldInfo.FieldType);
            }
        }

        /* Phase 7 架构师审查 P0 修复：修正 TypeDefs 中的 NameStringRef
         *  TypeExtractor.ConvertClassToTypeDef 将 NameStringRef 硬编码为 0
         *  导致所有类型的签名计算基于错误的类型名（始终取 StringTable[0]）
         *  此处遍历 TypeDefs，根据 AstData.Classes 中的类名查找 EarlyStringTable 中的正确索引
         *  确保编译器端签名计算使用正确的类型名，与运行时端 FIrTypeDef::Name 对齐 */
        for (int32_t TypeIdx = 0; TypeIdx < TypeDefs.Num() && TypeIdx < AstData.Classes.Num(); ++TypeIdx)
        {
            const FString& ClassName = AstData.Classes[TypeIdx].ClassName;
            int32_t NameIndex = EarlyStringTable.Find(ClassName);
            if (NameIndex != INDEX_NONE)
            {
                TypeDefs[TypeIdx].NameStringRef = NameIndex;
            }
            else
            {
                /* 类型名不在字符串表中，使用类索引作为回退（避免所有类型都使用索引 0） */
                TypeDefs[TypeIdx].NameStringRef = TypeIdx * 3;
            }
        }

        FIrFieldExtractor FieldExtractor;
        TArray<FIrpFieldDefinition> FieldDefs;
        if (!FieldExtractor.Extract(AstData, TypeDefs, EarlyStringTable, FieldDefs))
        {
            const TArray<FString>& FieldErrors = FieldExtractor.GetErrors();
            for (const FString& Err : FieldErrors)
            {
                CompileLog.Add(FString::Printf(TEXT("[Error] 字段提取错误: %s "), *Err));
            }
            Parser.Shutdown();
            continue;
        }
        CompileLog.Add(FString::Printf(TEXT("[Info] FieldExtractor 提取 %d 个字段定义 "), FieldDefs.Num()));

        /* ---- 第 3 步：MethodExtractor 从 AST 提取方法定义 ---- */
        FIrMethodExtractor MethodExtractor;
        TArray<FIrpMethodDefinition> MethodDefs;
        if (!MethodExtractor.Extract(AstData, MethodDefs))
        {
            const TArray<FString>& MethodErrors = MethodExtractor.GetErrors();
            for (const FString& Err : MethodErrors)
            {
                CompileLog.Add(FString::Printf(TEXT("[Error] 方法提取错误: %s "), *Err));
            }
            Parser.Shutdown();
            continue;
        }
        CompileLog.Add(FString::Printf(TEXT("[Info] MethodExtractor 提取 %d 个方法定义 "), MethodDefs.Num()));

        /* ---- 第 4 步：IrGenerator 将方法语义翻译为栈式 IR ---- */
        FIrGenerator Generator;

        /* 字符串表已在第 2.5 步提前构建为 EarlyStringTable，此处直接复用 */
        Generator.SetTypeDefs(TypeDefs, EarlyStringTable);
        Generator.SetMethodDefs(MethodDefs, EarlyStringTable);
        Generator.SetFieldDefs(FieldDefs, EarlyStringTable);

        TArray<FIrpMethod> StackIrMethods;
        for (const FAstClassInfo& ClassInfo : AstData.Classes)
        {
            TArray<FIrpMethod> TypeMethods;
            if (!Generator.GenerateTypeMethods(ClassInfo, TypeMethods))
            {
                const TArray<FString>& GenErrors = Generator.GetErrors();
                for (const FString& Err : GenErrors)
                {
                    CompileLog.Add(FString::Printf(TEXT("[Error] IR 生成错误: %s "), *Err));
                }
            }
            StackIrMethods.Append(TypeMethods);
        }
        CompileLog.Add(FString::Printf(TEXT("[Info] IrGenerator 生成 %d 个栈式 IR 方法 "), StackIrMethods.Num()));

        /* ---- 第 5 步：IrTransform 将栈式 IR 转换为寄存器 IR ---- */
        FIrTransform Transform;
        TArray<FIrpMethod> RegIrMethods;
        for (const FIrpMethod& StackMethod : StackIrMethods)
        {
            FIrpMethod RegMethod;
            if (!Transform.Transform(StackMethod, RegMethod))
            {
                const TArray<FString>& TransErrors = Transform.GetErrors();
                for (const FString& Err : TransErrors)
                {
                    CompileLog.Add(FString::Printf(TEXT("[Error] IR 转换错误: %s "), *Err));
                }
                continue;
            }
            RegIrMethods.Add(RegMethod);
        }
        CompileLog.Add(FString::Printf(TEXT("[Info] IrTransform 转换为 %d 个寄存器 IR 方法 "), RegIrMethods.Num()));

        /* ---- 第 6 步：IrOptimizer 优化寄存器 IR ---- */
        FIrOptimizer Optimizer;
        for (FIrpMethod& Method : RegIrMethods)
        {
            if (!Optimizer.Optimize(Method))
            {
                const TArray<FString>& OptErrors = Optimizer.GetErrors();
                for (const FString& Err : OptErrors)
                {
                    CompileLog.Add(FString::Printf(TEXT("[Error] IR 优化错误: %s "), *Err));
                }
            }
        }
        CompileLog.Add(TEXT("[Info] IrOptimizer 优化完成 "));

        /* ---- 第 7 步：DllPackager 打包为热更新 DLL ---- */
        FIrDllPackager Packager;

        /* 字符串表已在第 4 步提前构建为 EarlyStringTable，此处直接复用 */
        TArray<FString>& StringTable = EarlyStringTable;

        /* 计算输出路径 */
        FString OutputDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Ir2Cpp"));
        IFileManager::Get().MakeDirectory(*OutputDir, true);
        FString OutputPath = FPaths::Combine(OutputDir, FPaths::GetCleanFilename(ModulePath) + TEXT(".ir.dll"));

        /* AOT 签名哈希：使用 VersionSigner 基于类型定义和字符串表计算语义对齐哈希
         *  确保编译器端生成的签名与运行时端 VersionChecker 计算的签名算法一致
         *  Phase 7：打通补丁安全验证链路，替换原占位值 0 */
        FIrVersionSigner VersionSigner;
        uint64_t AotSignatureHash = VersionSigner.GenerateAotSignature(TypeDefs, StringTable);

        /* 字段定义已由 FieldExtractor 在第 2.5 步提取到 FieldDefs 中 */

        if (!Packager.Package(TypeDefs, MethodDefs, FieldDefs, RegIrMethods, StringTable, AotSignatureHash, OutputPath))
        {
            const TArray<FString>& PkgErrors = Packager.GetErrors();
            for (const FString& Err : PkgErrors)
            {
                CompileLog.Add(FString::Printf(TEXT("[Error] DLL 打包错误: %s "), *Err));
            }
            Parser.Shutdown();
            continue;
        }
        CompileLog.Add(FString::Printf(TEXT("[Info] DllPackager 打包完成: %s "), *OutputPath));

        Parser.Shutdown();
        CompileLog.Add(FString::Printf(TEXT("[Info] 模块编译完成: %s "), *ModulePath));
    }

    return true;
}

/**
 * 获取编译输出日志
 */
const TArray<FString>& FIr2CppModule::GetCompileLog() const
{
    return CompileLog;
}

/**
 * 注册编辑器菜单和工具栏
 */
void FIr2CppModule::RegisterMenus()
{
    /* 注册 Window 菜单下的 Ir2Cpp Hot Update 菜单项 */
    UToolMenus::RegisterStartupCallback(
        FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FIr2CppModule::RegisterMenus_Internal)
    );
}

/**
 * RegisterMenus 的内部实现，由 UToolMenus 启动回调触发
 */
void FIr2CppModule::RegisterMenus_Internal()
{
    FToolMenuOwnerScoped OwnerScoped(this);

    /* 在 Window 菜单下添加 Ir2Cpp Hot Update 菜单项 */
    UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Window");
    FToolMenuSection& Section = Menu->FindOrAddSection("WindowLayout");
    Section.AddMenuEntryWithCommandList(
        FIr2CppCommands::Get().OpenIr2CppPanel,
        PluginCommands,
        LOCTEXT("Ir2CppHotUpdate", "Ir2Cpp Hot Update"),
        LOCTEXT("Ir2CppHotUpdateTooltip", "Open the Ir2Cpp hot update compiler panel"),
        FSlateIcon(FEditorStyle::GetStyleSetName(), "LevelEditor.Tabs.StatsViewer")
    );
}

/**
 * 注册编译命令
 */
void FIr2CppModule::RegisterCommands()
{
    PluginCommands = MakeShareable(new FUICommandList);

    PluginCommands->MapAction(
        FIr2CppCommands::Get().OpenIr2CppPanel,
        FExecuteAction::CreateRaw(this, &FIr2CppModule::OnOpenIr2CppPanel),
        FCanExecuteAction()
    );

    PluginCommands->MapAction(
        FIr2CppCommands::Get().CompileHotUpdate,
        FExecuteAction::CreateRaw(this, &FIr2CppModule::OnCompileHotUpdate),
        FCanExecuteAction()
    );
}

/**
 * 打开 Ir2Cpp 面板
 */
void FIr2CppModule::OnOpenIr2CppPanel()
{
    FGlobalTabmanager::Get()->TryInvokeTab(Ir2CppTabName);
}

/**
 * 编译热更新模块
 */
void FIr2CppModule::OnCompileHotUpdate()
{
    /* 获取面板当前选中的模块路径并触发编译 */
    if (Ir2CppTabPtr.IsValid())
    {
        TSharedPtr<SIr2CppPanel> Panel = StaticCastSharedPtr<SIr2CppPanel>(Ir2CppTabPtr->GetContent());
        if (Panel.IsValid())
        {
            Panel->OnCompileClicked();
        }
    }
}

#undef LOCTEXT_NAMESPACE
