#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

/**
 * Ir2Cpp 编辑器命令
 */
class FIr2CppCommands : public TCommands<FIr2CppCommands>
{
public:
    FIr2CppCommands();

    /** 注册命令 */
    virtual void RegisterCommands() override;

    /** 打开 Ir2Cpp 面板命令 */
    TSharedPtr<FUICommandInfo> OpenIr2CppPanel;
    /** 编译热更新模块命令 */
    TSharedPtr<FUICommandInfo> CompileHotUpdate;
};
