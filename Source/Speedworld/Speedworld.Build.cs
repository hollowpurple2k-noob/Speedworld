using UnrealBuildTool;

public class Speedworld : ModuleRules
{
    public Speedworld(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "EnhancedInput",
            "ChaosVehicles",
            "ChaosVehiclesCore",
            "PhysicsCore"
        });
    }
}
