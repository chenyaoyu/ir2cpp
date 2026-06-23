#include "SIr2CppPanel.h"
#include "Ir2CppModule.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Input/SCheckBox.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"

#define LOCTEXT_NAMESPACE "SIr2CppPanel"

/**
 * 构造面板
 * 构建 UI 布局：模块列表、编译按钮、日志区域
 */
void SIr2CppPanel::Construct(const FArguments& InArgs)
{
    /* 初始刷新模块列表 */
    RefreshModuleList();

    ChildSlot
    [
        SNew(SVerticalBox)

        /* ---- 标题区域 ---- */
        + SVerticalBox::Slot()
        .AutoHeight()
        .Padding(8.0f, 4.0f)
        [
            SNew(STextBlock)
            .Text(LOCTEXT("PanelTitle", "Ir2Cpp Hot Update Compiler"))
            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
        ]

        /* ---- 分隔线 ---- */
        + SVerticalBox::Slot()
        .AutoHeight()
        .Padding(0.0f, 2.0f)
        [
            SNew(SSeparator)
        ]

        /* ---- 模块列表区域 ---- */
        + SVerticalBox::Slot()
        .AutoHeight()
        .Padding(8.0f, 4.0f)
        [
            SNew(SHorizontalBox)

            + SHorizontalBox::Slot()
            .AutoWidth()
            .VAlign(VAlign_Center)
            .Padding(0.0f, 0.0f, 8.0f, 0.0f)
            [
                SNew(STextBlock)
                .Text(LOCTEXT("ModuleLabel", "Module: "))
            ]

            + SHorizontalBox::Slot()
            .FillWidth(1.0f)
            [
                SNew(SEditableTextBox)
                .Text_Lambda([this]() -> FText { return FText::FromString(SelectedModulePath); })
                .OnTextChanged_Lambda([this](const FText& NewText) { SelectedModulePath = NewText.ToString(); })
                .HintText(LOCTEXT("ModuleHint", "Select or enter module path..."))
            ]
        ]

        /* ---- 模块列表视图 ---- */
        + SVerticalBox::Slot()
        .FillHeight(0.3f)
        .Padding(8.0f, 4.0f)
        [
            SNew(SBorder)
            .BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
            [
                SNew(SScrollBox)

                + SScrollBox::Slot()
                [
                    SNew(SVerticalBox)

                    + SVerticalBox::Slot()
                    .AutoHeight()
                    [
                        SNew(STextBlock)
                        .Text(LOCTEXT("AvailableModules", "Available Modules:"))
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
                    ]

                    + SVerticalBox::Slot()
                    .FillHeight(1.0f)
                    [
                        SNew(SListView<TSharedPtr<FString>>)
                        .ListItemsSource(&ModuleListItems)
                        .OnGenerateRow_Lambda([](TSharedPtr<FString> Item, const TSharedRef<STableViewBase>& OwnerTable) -> TSharedRef<ITableRow>
                        {
                            return SNew(STableRow<TSharedPtr<FString>>, OwnerTable)
                            [
                                SNew(STextBlock)
                                .Text(FText::FromString(*Item.Get()))
                            ];
                        })
                        .OnSelectionChanged_Lambda([this](TSharedPtr<FString> Item, ESelectInfo::Type SelectInfo)
                        {
                            if (Item.IsValid())
                            {
                                SelectedModulePath = *Item.Get();
                            }
                        })
                    ]
                ]
            ]
        ]

        /* ---- 按钮区域 ---- */
        + SVerticalBox::Slot()
        .AutoHeight()
        .Padding(8.0f, 4.0f)
        [
            SNew(SHorizontalBox)

            + SHorizontalBox::Slot()
            .AutoWidth()
            .Padding(0.0f, 0.0f, 4.0f, 0.0f)
            [
                SNew(SButton)
                .Text(LOCTEXT("RefreshButton", "Refresh"))
                .OnClicked(this, &SIr2CppPanel::OnRefreshClicked)
            ]

            + SHorizontalBox::Slot()
            .AutoWidth()
            .Padding(4.0f, 0.0f, 4.0f, 0.0f)
            [
                SNew(SButton)
                .Text(LOCTEXT("CompileButton", "Compile"))
                .OnClicked(this, &SIr2CppPanel::OnCompileClicked)
            ]

            + SHorizontalBox::Slot()
            .AutoWidth()
            .Padding(4.0f, 0.0f, 0.0f, 0.0f)
            [
                SNew(SButton)
                .Text(LOCTEXT("ClearLogButton", "Clear Log"))
                .OnClicked(this, &SIr2CppPanel::OnClearLogClicked)
            ]
        ]

        /* ---- 日志区域 ---- */
        + SVerticalBox::Slot()
        .FillHeight(0.5f)
        .Padding(8.0f, 4.0f)
        [
            SNew(SBorder)
            .BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
            [
                SNew(SScrollBox)

                + SScrollBox::Slot()
                [
                    SNew(STextBlock)
                    .Text(this, &SIr2CppPanel::GetLogText)
                    .AutoWrapText(true)
                ]
            ]
        ]
    ];
}

/**
 * 刷新模块列表
 * 扫描项目的 Source 目录，列出可热更新的模块
 */
void SIr2CppPanel::RefreshModuleList()
{
    ModulePaths.Empty();
    ModuleListItems.Empty();

    FString SourceDir = FPaths::Combine(FPaths::ProjectDir(), TEXT("Source"));

    /* 检查 Source 目录是否存在 */
    if (!FPaths::DirectoryExists(SourceDir))
    {
        LogContent += TEXT("[Warn] Source directory not found: ") + SourceDir + TEXT("\n");
        return;
    }

    /* 遍历 Source 目录下的子目录，每个子目录视为一个模块 */
    TArray<FString> FoundDirs;
    IFileManager::Get().FindFiles(FoundDirs, *SourceDir, false, true);

    for (const FString& DirName : FoundDirs)
    {
        FString FullPath = FPaths::Combine(SourceDir, DirName);

        /* 检查是否包含 .Build.cs 文件，以确认是有效的 UE 模块 */
        TArray<FString> BuildCsFiles;
        IFileManager::Get().FindFiles(BuildCsFiles, *FullPath, TEXT("Build.cs"));

        if (BuildCsFiles.Num() > 0)
        {
            ModulePaths.Add(FullPath);
            ModuleListItems.Add(MakeShareable(new FString(DirName)));
        }
    }

    LogContent += FString::Printf(TEXT("[Info] Found %d module(s) in Source directory\n"), ModulePaths.Num());
}

/**
 * 触发编译
 */
FReply SIr2CppPanel::OnCompileClicked()
{
    TArray<FString> PathsToCompile;

    /* 如果有选中的模块路径，编译选中的；否则编译所有 */
    if (!SelectedModulePath.IsEmpty())
    {
        PathsToCompile.Add(SelectedModulePath);
    }
    else
    {
        PathsToCompile = ModulePaths;
    }

    /* 调用模块编译接口 */
    FIr2CppModule& Module = FIr2CppModule::Get();
    bool bSuccess = Module.CompileModules(PathsToCompile);

    /* 将编译日志追加到面板日志 */
    const TArray<FString>& CompileLog = Module.GetCompileLog();
    for (const FString& Line : CompileLog)
    {
        LogContent += Line + TEXT("\n");
    }

    if (bSuccess)
    {
        LogContent += TEXT("[Info] Compilation finished successfully\n");
    }
    else
    {
        LogContent += TEXT("[Error] Compilation finished with errors\n");
    }

    return FReply::Handled();
}

/**
 * 清空日志
 */
FReply SIr2CppPanel::OnClearLogClicked()
{
    LogContent.Empty();
    return FReply::Handled();
}

/**
 * 获取编译日志文本
 */
FText SIr2CppPanel::GetLogText() const
{
    return FText::FromString(LogContent);
}

/**
 * 刷新按钮点击
 */
FReply SIr2CppPanel::OnRefreshClicked()
{
    RefreshModuleList();
    return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
