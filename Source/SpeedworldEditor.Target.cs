using UnrealBuildTool;
using System.Collections.Generic;

public class SpeedworldEditorTarget : TargetRules
{
    public SpeedworldEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V5;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("Speedworld");
    }
}
