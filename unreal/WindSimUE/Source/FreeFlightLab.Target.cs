using UnrealBuildTool;
using System.Collections.Generic;

// The name of the program that players start (ADR-0035). The project and its module stay WindSimUE.
public class FreeFlightLabTarget : TargetRules
{
    public FreeFlightLabTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.AddRange(new string[] { "WindSimUE" });
    }
}
