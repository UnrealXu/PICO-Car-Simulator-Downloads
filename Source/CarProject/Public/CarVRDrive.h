#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CarVRDrive.generated.h"

class UInstancedStaticMeshComponent;
class USceneComponent;
class UCarDriveMap;
struct FXRHandTrackingState;

enum class ECarDriveGear : uint8 { Park, Reverse, Neutral, Drive };
enum class ECarDriveMode : uint8 { Comfort, Standard, Sport };

struct FCarKeyboardDrive
{
    float Steering = 0.0f;
    bool bThrottle = false;
    bool bBrake = false;
};

UCLASS()
class UCarVRDrive : public UActorComponent
{
    GENERATED_BODY()

public:
    void Initialize(AActor* InCar, const FTransform& InShowroom, bool bInElectric = false);
    void Update(float DeltaTime, bool bEngineOn, const FXRHandTrackingState& Left, const FXRHandTrackingState& Right,
        bool bAllowEasyInput = true, const FCarKeyboardDrive* Keyboard = nullptr);
    bool Shift(ECarDriveGear NewGear, bool bEngineOn, bool bBrakeHeld = false);
    void PrepareRoute();
    void RequestPark();
    void RecoverFromCrash(const FTransform& SafePose, AActor* Rider, bool bEngineOn);
    void ReturnToShowroom(AActor* Rider);
    void ResetSession(AActor* Rider = nullptr);
    void AlignAtMapStart();
    bool IsParked() const { return Gear == ECarDriveGear::Park && FMath::IsNearlyZero(Speed); }
    static TArray<FVector> GetRouteCenterline(const FTransform& Origin);
    bool HasRoute() const { return bRouteActive; }
    bool HasReachedRoadEnd() const { return bReachedRoadEnd; }
    bool ConsumeRoadEndTriggered();
    bool IsCrashActive() const { return bCrashActive; }
    bool IsLastCrashSevere() const { return bLastCrashSevere; }
    float GetLastCrashSpeedKph() const { return LastCrashSpeedKph; }
    bool ConsumeCrashTriggered();
    bool ConsumeGearShifted();
    bool IsHandNearSelector() const { return bHandNearSelector; }
    float GetDriveDurationSeconds() const { return DriveDurationSeconds; }
    int32 GetPeakSpeedKph() const { return PeakSpeedKph; }
    int32 GetCollisionCount() const { return CollisionCount; }
    void SetAudiSelectorHint(const FText& Hint, float Duration = 2.5f);
    bool HasWheelGrip() const { return bWheelHeld; }
    bool IsAudiSteeringWithRightHandOnly() const { return !bElectric && bWheelHeld && !bTwoHandSteering; }
    FText GetGearLabel() const;
    float GetSpeedExactKph() const { return FMath::Abs(Speed) * 0.036f; }
    int32 GetSpeedKph() const { return FMath::RoundToInt(GetSpeedExactKph()); }
    float GetEngineRPM() const { return EngineRPM; }
    float GetTripKm() const { return TripCm * 0.00001f; }
    FText GetInstrumentGear() const;
    ECarDriveGear GetGear() const { return Gear; }
    void SetDriveMode(ECarDriveMode NewMode);
    ECarDriveMode GetDriveMode() const { return DriveMode; }
    int32 GetDriveModeTopSpeedKph() const;
    FText GetDriveModeLabel() const;
    int32 GetInstrumentGearIndex() const { return static_cast<int32>(Gear) + (Gear == ECarDriveGear::Drive ? ForwardRatio : 0) + (DriveMode == ECarDriveMode::Sport ? 16 : 0); }
    bool IsBraking() const { return bBraking; }
    bool IsHoldingSelector() const { return bSelectorHeld; }
    const FText& GetAudiSelectorHint() const { return AudiSelectorHint; }
    void ResetAudiSelector();
    bool IsElectric() const { return bElectric; }
    bool IsEasyDriving() const { return bEasyDriving; }
    void StartEasyDriving();
    bool IsRigReady() const { return Wheel.IsValid() && Selector.IsValid() && Wheels.Num() == 4; }
    TOptional<FVector> GetAxleMidpoint() const;
    FVector WheelCenter() const;
    FVector SelectorCenter() const;
#if !UE_BUILD_SHIPPING
    bool Validate(bool bEngineOn, TFunctionRef<void()> Observe);
    bool ValidateEasyDrive();
    void ReadBenchmarkHands(const TArray<FVector>& Route, FXRHandTrackingState& Left, FXRHandTrackingState& Right) const;
#endif

private:
    struct FDriveHand
    {
        FVector Palm = FVector::ZeroVector;
        FVector PinchPoint = FVector::ZeroVector;
        FVector IndexTip = FVector::ZeroVector;
        double GripDistanceCm = 0.0;
        double PinchDistanceCm = 0.0;
        bool bTracked = false;
        bool bGrip = false;
        bool bPinch = false;
    };

    static FDriveHand ReadHand(const FXRHandTrackingState& State, const FTransform& Pose, double WorldUnitsPerCm);
    void UpdateAudiSelector(float Step, bool bEngineOn, const FDriveHand& Right);
    bool CreateRoad();
    FTransform MapStart() const;
    void MoveCar(const FTransform& Destination, AActor* Rider);
    void UpdateParts(bool bSteeringChanged, bool bSelectorChanged, bool bWheelsChanged);
    void UpdatePowertrain(float Step, bool bEngineOn, bool bThrottle);
    FVector WheelPlane() const;

    struct FWheelVisual
    {
        TWeakObjectPtr<USceneComponent> Component;
        FTransform AtRest;
        FVector Center;
        bool bFront;
    };
    TArray<FWheelVisual> Wheels;

    UPROPERTY()
    TObjectPtr<AActor> Car;

    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> Road;

    UPROPERTY()
    TObjectPtr<UCarDriveMap> DriveMap;

    TWeakObjectPtr<USceneComponent> Wheel;
    TWeakObjectPtr<USceneComponent> Selector;
    FQuat WheelRest = FQuat::Identity;
    FTransform ElectricWheelRest;
    FTransform SelectorRest;
    FVector ElectricWheelCenter = FVector::ZeroVector;
    FVector ElectricSelectorCenter = FVector::ZeroVector;
    FVector RearAxleLocal = FVector::ZeroVector;
    float WheelbaseCm = 275.0f;
    float TireRadiusCm = 33.0f;
    bool bElectric = false;
    bool bEasyDriving = false;
    bool bEasyInputArmed = false;
    bool bEasyHandEngaged = false;
    double EasyHandCenterY = 0.0;
    bool bSelectorPinchGrip = false;
    float ElectricSelectorTravel = 0.0f;
    float SelectorStartX = 0.0f;
    int32 SelectorDetents = 0;
    float AudiSelectorAngle = 0.0f;
    FVector AudiSelectorStart = FVector::ZeroVector;
    FVector AudiSelectorLast = FVector::ZeroVector;
    float AudiSelectorLean = 0.0f;
    float AudiSelectorLostTime = 0.0f;
    float AudiSelectorHintTime = 0.0f;
    FText AudiSelectorHint;
    bool bAudiSelectorConsumed = false;
    bool bAudiSelectorNeedsRelease = false;
    bool bAudiPalmGrabArmed = true;
    FTransform Showroom;
    ECarDriveGear Gear = ECarDriveGear::Park;
    ECarDriveMode DriveMode = ECarDriveMode::Standard;
    float Speed = 0.0f;
    float EngineRPM = 0.0f;
    float TripCm = 0.0f;
    int32 ForwardRatio = 0;
    bool bBraking = false;
    float Steering = 0.0f;
    float GripAngle = 0.0f;
    float WheelRoll = 0.0f;
    bool bWheelHeld = false;
    bool bTwoHandSteering = false;
    bool bSelectorHeld = false;
    bool bParking = false;
    bool bRouteActive = false;
    bool bReachedRoadEnd = false;
    bool bRoadEndJustReached = false;
    bool bCrashActive = false;
    bool bCrashJustTriggered = false;
    bool bLastCrashSevere = false;
    float LastCrashSpeedKph = 0.0f;
    bool bGearJustShifted = false;
    bool bHandNearSelector = false;
    float DriveDurationSeconds = 0.0f;
    int32 PeakSpeedKph = 0;
    int32 CollisionCount = 0;
};
