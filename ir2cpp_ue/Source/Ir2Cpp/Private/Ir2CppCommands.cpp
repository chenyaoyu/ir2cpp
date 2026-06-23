#include "Ir2CppCommands.h"
#include "Framework/Commands/UICommandInfo.h"

#define LOCTEXT_NAMESPACE "FIr2CppCommands"

/**
 * 构造函数
 * 设置命令上下文名称和样式集
 */
FIr2CppCommands::FIr2CppCommands()
    : TCommands<FIr2CppCommands>(
        TEXT("Ir2Cpp"),
        LOCTEXT("Ir2CppCommands", "Ir2Cpp Hot Update"),
        NAME_None,
        FEditorStyle::GetStyleSetName()
    )
{
}

/**
 * 注册命令
 * 定义打开面板和编译热更新模块的 UI 命令
 */
void FIr2CppCommands::RegisterCommands()
{
    /** 打开 Ir2Cpp 面板命令 */
    UI_COMMAND(OpenIr2CppPanel,
        "Open Ir2Cpp Panel",
        "Open the Ir2Cpp hot update compiler panel",
        EUserInterfaceActionType::Button,
        FInputChord()
    );

    /** 编译热更新模块命令 */
    UI_COMMAND(CompileHotUpdate,
        "Compile Hot Update",
        "Compile selected modules to IR DLL for hot update",
        EUserInterfaceActionType::Button,
        FInputChord()
    );
}

#undef LOCTEXT_NAMESPACE
