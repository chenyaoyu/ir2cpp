using UnrealBuildTool;

public class Ir2Cpp : ModuleRules
{
    public Ir2Cpp(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "Slate",
            "SlateCore",
            "UnrealEd",
            "EditorStyle",
            "ToolMenus",
            "InputCore",
            "Projects",
        });

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "ToolMenus",
        });
    }
}
