#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CarDriveMap.generated.h"

class UInstancedStaticMeshComponent;
class UPrimitiveComponent;

enum class ECarDriveMap : uint8 { Showroom, SaltLake, Mountain, Coast };

struct FCarRoadSample
{
    FVector Center;
    FVector Tangent;
    double HalfWidth;
    double Distance;
};

struct FCarRoadProjection
{
    double Height = 0;
    double HalfWidth = 0;
    double Offset = 0;
    double SignedOffset = 0;
    double Distance = 0;
    FVector Tangent = FVector::ForwardVector;
};

struct FCarRoadTunnel
{
    double Entrance;
    double Exit;
};

struct FCarDriveRoute
{
    static constexpr double BodyHeightCm = 27.0;
    static constexpr double LaneWidthCm = 365.0;
    static constexpr double PlayerLaneCm = LaneWidthCm * 1.5;
    static constexpr double StagingCm = 8500.0;
    static constexpr double DriveLengthCm = 500000.0;
    static constexpr double TunnelWallCm = 1020.0;
    static constexpr double ParkingApronCm = 4400.0;
    TArray<FCarRoadSample> Samples;
    TArray<FVector> Overview;
    TArray<FCarRoadTunnel> Tunnels;
    TArray<double> Crossings;
    int32 PostedSpeedKph = 60;
    FCarRoadProjection Project(const FVector& Position) const;
    FCarRoadSample Sample(double Distance) const;
    bool IsTunnelAt(double Distance, double Before = 0.0, double After = 0.0) const;
    int32 GetSpeedLimitKph(double Distance) const;
    TArray<FVector> Centerline(double LaneOffset = 0) const;
    double Length() const { return Samples.IsEmpty() ? 0.0 : Samples.Last().Distance; }
};

// These environments share the showroom's vehicles and sun. Only the selected road is resident.
UCLASS()
class UCarDriveMap : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    bool Select(ECarDriveMap Map, const FTransform& Showroom, AActor* PlayerCar);
    void SetSceneVisible(bool bVisible);
    void ResetTrafficFlow();
    void SetTrafficPlayer(AActor* PlayerCar) { TrafficPlayer = PlayerCar; }
    bool WouldHitTraffic(const FTransform& Before, const FTransform& After, const FCarRoadProjection& Road) const;
    bool IsOncomingWarningActive() const { return bOncomingWarning; }
    double GetOncomingWarningGapCm() const { return OncomingWarningGapCm; }
    bool ConsumeOncomingImpact(float& OutClosingSpeedKph);
    float EstimateTrafficHitSpeedKph(const FVector& PlayerLocation, float PlayerSpeedCmPerSec) const;
    void TriggerDamagedTrafficCar(const FVector& PlayerLocation, bool bSevere);
    void ClearDamagedTrafficEffects();
    bool HasDamagedTrafficVisuals() const { return bDamagedCarActive; }
    TOptional<FTransform> ComputeSafeLanePose(const FVector& CurrentLocation) const;
    void ClearTrafficAround(double PlayerDistance, double ClearAheadCm = 9500.0, double ClearBehindCm = 1800.0);
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    virtual bool IsTickable() const override;
    ECarDriveMap GetSelected() const { return Selected; }
    const FCarDriveRoute* GetRoute() const { return Route.Samples.IsEmpty() ? nullptr : &Route; }
    bool GetVehicleTunnelState(const FVector& Location, bool bApproach = false) const;
    static FText GetName(ECarDriveMap Map);
    static FText GetDescription(ECarDriveMap Map);
    static FCarDriveRoute BuildRoute(ECarDriveMap Map, const FTransform& Showroom);
#if !UE_BUILD_SHIPPING
    void LogTrafficState() const;
    void LogRoadValidation() const;
    void LogFleetValidation() const;
    TOptional<FTransform> InspectTraffic(int32 Kind);
    void ResumeTraffic() { bInspectTraffic = false; }
#endif

private:
    static constexpr int32 TrafficKindCount = 3;
    struct FTrafficCar
    {
        double Distance = 0;
        float Speed = 0;
        float Cruise = 0;
        int32 Slot = INDEX_NONE;
        int32 Kind = 0;
    };

    void StartTraffic();
    void StopTraffic();
    void UpdateTrafficAudio();
    void UpdateOncomingWarningVisuals(float Step, bool bHasThreat, const FTransform& ThreatPose, int32 ThreatKind);
    void UpdateDamagedTrafficVisuals(float Step);
    UPROPERTY()
    TArray<TObjectPtr<class UAudioComponent>> LaneAudio;
    UPROPERTY()
    TArray<TObjectPtr<class UStaticMeshComponent>> OncomingFlashGlows;
    UPROPERTY()
    TArray<TObjectPtr<class UWidgetComponent>> CrashSmokePuffs;
    UPROPERTY()
    TObjectPtr<class UTexture2D> SmokePuffTexture;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> CrashDebrisMesh;
    UPROPERTY()
    TObjectPtr<class USoundBase> TrafficHornWave;
    UPROPERTY()
    TObjectPtr<class USoundAttenuation> TrafficHornAttenuation;
    bool bOncomingWarning = false;
    bool bOncomingImpactPending = false;
    float PendingOncomingImpactSpeedKph = 0.0f;
    double OncomingWarningGapCm = TNumericLimits<double>::Max();
    double NextOncomingHornTime = 0.0;
    float OncomingFlashTimer = 0.0f;
    bool bDamagedCarActive = false;
    int32 DamagedCarLane = INDEX_NONE;
    int32 DamagedCarSlot = INDEX_NONE;
    double DamagedCarDistance = 0.0;
    int32 DamagedCarKind = 0;
    float DamagedCarYawSign = 1.0f;
    float DamagedCarTimer = 0.0f;
    FVector DamagedHoodOrigin = FVector::ZeroVector;
    FTransform DamagedCarVisualPose = FTransform::Identity;
    void DrawTraffic(double PlayerDistance);
    FTransform TrafficPose(double Distance, int32 Lane, int32 Kind) const;
    void ApplyRoadBackdrop();
    void RestoreRoadBackdrop();

    UPROPERTY()
    TObjectPtr<AActor> Scenery;
    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> TrafficMeshes;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> TrafficShadows;
    TWeakObjectPtr<AActor> TrafficPlayer;
    TArray<TWeakObjectPtr<UPrimitiveComponent>> HiddenBackdrop;
    struct FHiddenRoadInstance
    {
        TWeakObjectPtr<UInstancedStaticMeshComponent> Component;
        int32 Index;
        FTransform Pose;
    };
    TArray<FHiddenRoadInstance> HiddenBackdropInstances;
    int32 FacedSigns = 0;
    int32 TunnelFixtures = 0;
    int32 RejectedObstructions = 0;
    TArray<FTrafficCar> TrafficLanes[2];
    TArray<FTransform> TrafficTransforms[TrafficKindCount];
    TArray<FTransform> TrafficShadowTransforms;
    int32 VisibleTraffic[2] = {};
    bool bSceneVisible = false;
#if !UE_BUILD_SHIPPING
    bool bInspectTraffic = false;
#endif
    FCarDriveRoute Route;
    ECarDriveMap Selected = ECarDriveMap::Showroom;
};
