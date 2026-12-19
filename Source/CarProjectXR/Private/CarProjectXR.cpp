#include "Features/IModularFeatures.h"
#include "InputCoreTypes.h"
#include "IOpenXRExtensionPlugin.h"
#include "IOpenXRHMDModule.h"
#include "Modules/ModuleManager.h"
#include "OpenXRCore.h"

namespace
{
constexpr ANSICHAR GenericControllerExtension[] = "XR_KHR_generic_controller";
constexpr ANSICHAR GenericControllerProfile[] = "/interaction_profiles/khr/generic_controller";
}

class FCarProjectXRModule final : public IModuleInterface, private IOpenXRExtensionPlugin
{
    void StartupModule() override
    {
        const auto RegisterKey = [](const TCHAR* Name, bool bAxis)
        {
            const FKey Key{FName(Name)};
            const uint32 Flags = FKeyDetails::GamepadKey | FKeyDetails::NotBlueprintBindableKey |
                (bAxis ? FKeyDetails::Axis1D : 0);
            EKeys::AddKey(FKeyDetails(Key, FText::FromString(Name), Flags, EKeys::NAME_GamepadCategory));
        };
        RegisterKey(TEXT("KhronosGeneric_Left_Thumbstick_X"), true);
        RegisterKey(TEXT("KhronosGeneric_Left_Thumbstick_Y"), true);
        RegisterKey(TEXT("KhronosGeneric_Right_Thumbstick_X"), true);
        RegisterKey(TEXT("KhronosGeneric_Right_Trigger_Axis"), true);
        RegisterKey(TEXT("KhronosGeneric_Right_Primary_Click"), false);
        RegisterKey(TEXT("KhronosGeneric_Right_Secondary_Click"), false);
        RegisterOpenXRExtensionModularFeature();
    }

    void ShutdownModule() override
    {
        UnregisterOpenXRExtensionModularFeature();
    }

    bool GetOptionalExtensions(TArray<const ANSICHAR*>& OutExtensions) override
    {
        OutExtensions.Add(GenericControllerExtension);
        return true;
    }

    bool GetInteractionProfiles(XrInstance Instance, TArray<FString>& Prefixes, TArray<XrPath>& Paths, TArray<bool>& Haptics) override
    {
        if (!IOpenXRHMDModule::Get().IsExtensionEnabled(GenericControllerExtension))
        {
            return false;
        }
        XrPath Path = XR_NULL_PATH;
        if (XR_FAILED(xrStringToPath(Instance, GenericControllerProfile, &Path)))
        {
            return false;
        }
        Prefixes.Add(TEXT("KhronosGeneric"));
        Paths.Add(Path);
        Haptics.Add(true);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial registered the Khronos generic controller profile"));
        return true;
    }
};

IMPLEMENT_MODULE(FCarProjectXRModule, CarProjectXR)
