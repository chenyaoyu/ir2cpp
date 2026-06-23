using UnrealBuildTool;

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
            "Projects",
        });

        /* 运行时模块不需要编辑器依赖 */
    }
}
