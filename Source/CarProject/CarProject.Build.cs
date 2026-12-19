using UnrealBuildTool;

public class CarProject : ModuleRules
{
    public CarProject(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] { "HeadMountedDisplay", "XRBase", "EyeTracker", "EnhancedInput", "InputCore", "Slate", "SlateCore", "UMG", "MediaAssets", "VariantManagerContent", "ProceduralMeshComponent" });
        PrivateDependencyModuleNames.AddRange(new[] { "HTTP", "Json" });
        PublicDependencyModuleNames.Add("PICOOpenXRPassthrough");
        if (Target.Platform == UnrealTargetPlatform.Android)
        {
            PrivateDependencyModuleNames.Add("Launch");
            AdditionalPropertiesForReceipt.Add("AndroidPlugin", System.IO.Path.Combine(ModuleDirectory, "CarGuide_Android.xml"));
            AdditionalPropertiesForReceipt.Add("AndroidPlugin", System.IO.Path.Combine(ModuleDirectory, "CarWindowLifecycle_Android.xml"));
            if (Target.Configuration != UnrealTargetConfiguration.Shipping)
            {
                PrivateDependencyModuleNames.Add("AudioMixer");
            }
            PrivateDependencyModuleNames.Add("CarProjectXR");
            PrivateDependencyModuleNames.Add("PICOOpenXRHandTracking");
            PrivateDependencyModuleNames.Add("PICOOpenXRHMD");
            PrivateDependencyModuleNames.Add("PICOOpenXRRuntimeSettings");
        }
    }
}
