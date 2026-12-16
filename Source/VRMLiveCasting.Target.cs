using UnrealBuildTool;
public class VRMLiveCastingTarget : TargetRules
{
    public VRMLiveCastingTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V5;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_5;
        ExtraModuleNames.Add("VRMLiveCasting");
    }
}
