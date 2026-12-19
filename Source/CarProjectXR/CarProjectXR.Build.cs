using UnrealBuildTool;

public class CarProjectXR : ModuleRules
{
    public CarProjectXR(ReadOnlyTargetRules Target) : base(Target)
    {
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore", "OpenXRHMD", "PICOOpenXRLoader" });
    }
}
