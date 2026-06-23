#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

/**
 * Ir2Cpp 编辑器面板
 * 提供模块选择、编译触发、输出日志的 UI
 */
class SIr2CppPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SIr2CppPanel) {}
    SLATE_END_ARGS()

    /** 构造面板 */
    void Construct(const FArguments& InArgs);

    /** 触发编译（可供外部模块调用） */
    FReply OnCompileClicked();

private:
    /** 刷新模块列表 */
    void RefreshModuleList();
    /** 清空日志 */
    FReply OnClearLogClicked();
    /** 获取编译日志文本 */
    FText GetLogText() const;
    /** 刷新按钮点击 */
    FReply OnRefreshClicked();

    /** 模块列表项（路径） */
    TArray<FString> ModulePaths;
    /** 模块列表项（用于 ListView 显示） */
    TArray<TSharedPtr<FString>> ModuleListItems;
    /** 当前选中的模块路径 */
    FString SelectedModulePath;
    /** 编译日志 */
    FString LogContent;
};
