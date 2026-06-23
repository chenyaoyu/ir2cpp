using UnrealBuildTool;
using System.IO;

public class Ir2CppRuntime : ModuleRules
{
    public Ir2CppRuntime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "Slate",
            "SlateCore",
        });

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "ProfilingDebugging",
        });

        /* Phase 7 架构师审查 P0 修复：iOS 平台添加 Objective-C++ 源文件
         *  UE 默认只自动包含 .cpp 文件，不包含 .mm 文件
         *  iOS 平台需要编译 IrIOSMemoryNotifier.mm 以实现内存压力通知桥接
         *  Mac 平台不使用 UIKit，不编译此文件（P1 修复：避免 UIKit 编译错误）
         *  其他平台不编译此文件，避免 Objective-C 编译错误 */
        if (Target.Platform == UnrealTargetPlatform.IOS)
        {
            PrivateSourceFileNames.Add("Platform/IrIOSMemoryNotifier.mm");
        }
    }
}
