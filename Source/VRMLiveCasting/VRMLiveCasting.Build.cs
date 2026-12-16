using UnrealBuildTool;
public class VRMLiveCasting : ModuleRules
{
    public VRMLiveCasting(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUseUnity = false;
        PublicDependencyModuleNames.AddRange(new string[] {
            "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore", "ApplicationCore",
            "Sockets", "Networking", "Json", "AnimGraphRuntime", "VRM4U", "VRM4ULoader"
        });
        PublicSystemLibraries.Add("Comdlg32.lib");
    }
}
