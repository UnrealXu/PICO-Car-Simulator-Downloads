#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CarVRCabin.generated.h"

class UCarVRDrive;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class UProceduralMeshComponent;
class USceneComponent;
class USpotLightComponent;
class UStaticMeshComponent;
class UTexture2D;
class UWidgetComponent;
struct FXRHandTrackingState;

enum class ECarCabinControl : uint8
{
    DriverHandle, PassengerHandle, DriverWindow, PassengerWindow, Horn, Headlights
};

UCLASS()
class UCarVRCabin : public UActorComponent
{
    GENERATED_BODY()

public:
    void Initialize(AActor* InCar, UCarVRDrive* InDrive, const FTransform& InShowroom, UWidgetComponent* InDisplay);
    void SetInstrumentsVisible(bool bVisible, bool bEngineOn);
    void SetDialDaylight(float Daylight);
    void Update(float DeltaTime, bool bEngineOn);
    bool UpdateControls(const FXRHandTrackingState& Left, const FXRHandTrackingState& Right,
        bool bEnabled, TFunctionRef<void(ECarCabinControl, bool)> Activate);
    bool SetWindow(bool bPassenger, bool bLower);
    void VisitControls(TFunctionRef<void(ECarCabinControl, const FVector&, double)> Visit) const;
    bool SetDoor(bool bPassenger, bool bOpen);
    void ResetDriveSession();
    void WithFactoryDoorAttachments(TFunctionRef<void()> Apply);
    bool IsWindowLowered(bool bPassenger) const { return Windows[bPassenger].Target > 0.5f; }
    void ToggleHeadlights();
    void UpdateRoadHeadlights(bool bRoad, bool bIgnition, bool bWeather, bool bTunnel);
    bool AreHeadlightsOn() const { return bLightsOn; }
    void SetHazardLights(bool bEnabled);
    bool AreHazardLightsOn() const { return bHazardLightsOn; }
    void SetOncomingWarning(bool bWarn);
    void TriggerSevereCrashEffects();
    void ClearCrashEffects();
    bool IsAirbagDeployed() const { return bAirbagActive; }
    bool IsWindshieldCracked() const { return bWindshieldCracked; }

#if !UE_BUILD_SHIPPING
    void CheckControls(TFunctionRef<void(ECarCabinControl, bool)> Activate);
    FVector2D GetNeedleAngles() const;
    void CaptureInstrumentForValidation(int32 Sample);
#endif

private:
    struct FNeedle
    {
        TWeakObjectPtr<USceneComponent> Mesh;
        FTransform OriginalRelative;
        FTransform VehicleRelative;
        FVector Pivot;
        FVector Axis;
        float Angle = 0.0f;
    };

    struct FDoorAttachment
    {
        TWeakObjectPtr<USceneComponent> Part;
        TWeakObjectPtr<USceneComponent> Parent;
        FName Socket;
    };

    struct FDoor
    {
        TWeakObjectPtr<USceneComponent> Hinge;
        FDoorAttachment FactoryHinge;
        FDoorAttachment FactoryWindow;
        FQuat ClosedRotation = FQuat::Identity;
        FVector Axis;
        float Position = 0.0f;
        float Target = 0.0f;
    };

    struct FGlass
    {
        TWeakObjectPtr<UMeshComponent> Mesh;
        FVector ClosedPosition;
        FVector Drop;
    };

    struct FWindow
    {
        TArray<FGlass> Glass;
        float Position = 0.0f;
        float Target = 0.0f;
    };

    struct FHeadlightSurface
    {
        TWeakObjectPtr<UMeshComponent> Mesh;
        TWeakObjectPtr<UMaterialInstanceDynamic> OriginalMaterial;
    };

    struct FControl
    {
        ECarCabinControl Id;
        TWeakObjectPtr<USceneComponent> Anchor;
        FVector Center;
        FVector Normal;
        double Radius;
        double LastActivation = -100.0;
    };

    struct FHandContact
    {
        TOptional<FVector> PreviousVehicleTip;
        int32 Latched = INDEX_NONE;
        int32 LiftControl = INDEX_NONE;
        bool bPinched = false;
    };

    void ApplyNeedle(FNeedle& Needle, float Angle);
    void EnsureCrashEffectAssets();
    void UpdateCrashEffects(float DeltaTime);
    void AddControl(ECarCabinControl Id, FName Part, const FVector& Center, const FVector& Normal, double Radius);
    void AddGlass(FName Part, bool bPassenger);
    void AddDoor(bool bPassenger, FName Hinge, FName Window);
    USceneComponent* FindPart(FName Name) const;
    void SetHeadlights(bool bEnabled);

    UPROPERTY()
    TObjectPtr<AActor> Car;
    UPROPERTY()
    TObjectPtr<UCarVRDrive> Drive;
    UPROPERTY()
    TObjectPtr<UWidgetComponent> Display;
    UPROPERTY()
    TArray<TObjectPtr<USpotLightComponent>> Headlights;
    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> HeadlightGlows;
    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> HeadlightEmitters;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> MobileHeadlightMaterial;
    UPROPERTY()
    TArray<TObjectPtr<UWidgetComponent>> DialFaces;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> OriginalDialInk;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> PrintedDialInk;

    FTransform Showroom;
    FNeedle Tachometer;
    FNeedle Speedometer;
    FWindow Windows[2];
    FDoor Doors[2];
    TArray<FControl> Controls;
    TArray<FHeadlightSurface> HeadlightSurfaces;
    FHandContact Hands[2];
    TWeakObjectPtr<USceneComponent> OriginalDisplay;
    TWeakObjectPtr<UMeshComponent> FactoryDial;
    int32 DialInkSlot = INDEX_NONE;
    bool bInstrumentsVisible = false;
    bool bPowered = false;
    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> GearPlate;
    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> AirbagMesh;
    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> AirbagDust;
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> AirbagDustTexture;
    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> WindshieldCrack;
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> WindshieldCrackTexture;
    FVector AirbagBaseLocal = FVector::ZeroVector;
    FQuat AirbagBaseRot = FQuat::Identity;
    bool bAirbagActive = false;
    bool bWindshieldCracked = false;
    float AirbagTimer = 0.0f;
    int32 GearPlateIndex = INDEX_NONE;
    bool bLightsOn = false;
    bool bLightsBeforeRoad = true;
    uint8 RoadLightState = 0;
    bool bDisplayedRoadArrival = false;
    bool bHazardLightsOn = false;
    bool bHazardBlinkPhase = false;
    bool bOncomingWarning = false;
    bool bDisplayedHazardBlink = false;
    bool bDisplayedOncomingWarning = false;
    float HazardTimer = 0.0f;
    int32 DisplayedSpeed = INDEX_NONE;
    int32 DisplayedGear = INDEX_NONE;
    int32 DisplayedTripTenths = INDEX_NONE;
    FText DisplayedSelectorHint;
};
