using UnrealBuildTool;
public class VRMLiveCastingEditorTarget : TargetRules
{
    public VRMLiveCastingEditorTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V5;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_5;
        ExtraModuleNames.Add("VRMLiveCasting");
    }
}
