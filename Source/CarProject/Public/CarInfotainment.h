#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CarInfotainment.generated.h"

class FBoolProperty;
class IInputProcessor;
class UAudioComponent;
class UMeshComponent;
class UWidgetComponent;
class UWidgetInteractionComponent;
class UCarVRDrive;
class SWidget;

enum class ECarNavigationCue : uint8
{
    Follow, LeftBend, RightBend, EnterTunnel, ExitTunnel, Crossing, Finish, Arrived, ReturnToRoad, TurnAround
};

struct FCarNavigationManeuver
{
    double Station;
    ECarNavigationCue Cue;
};

struct FCarNavigationDisplay
{
    FVector Position = FVector::ZeroVector;
    FVector Heading = FVector::ForwardVector;
    double Station = 0.0;
    double NextStation = -1.0;
    int32 RemainingMeters = INDEX_NONE;
    int32 NextMeters = INDEX_NONE;
    int32 SpeedLimit = 0;
    ECarNavigationCue Cue = ECarNavigationCue::Follow;
    FText CurrentRoad;
    FText Instruction;
    FText NextDistance;
    FText RemainingDistance;
};

UCLASS()
class UCarInfotainment : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    virtual void Deinitialize() override;
    bool ClickFromMouse(const FVector2D& DesktopPosition);
    UWidgetComponent* GetPoweredScreen() const;
    void ResetDriveSession();

#if !UE_BUILD_SHIPPING
    void Check(bool bDesktop);
    void CheckMusic();
    void LogDriveSession() const;
    void LogNavigation() const;
#endif

private:
    virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
    void FindScreen();
    void SetPower(bool bOn);
    void ToggleAudio();
    void PlayTrack(int32 Index, float StartSeconds = 0.0f);
    void StopMusic();
    void NextTrack();
    void OnTrackFinished(UAudioComponent* Component);
    bool SendClick(const FVector& Origin, const FVector& Direction);
    void UpdateNavigation();
    TSharedRef<SWidget> BuildInterface();

    UPROPERTY()
    TObjectPtr<AActor> Vehicle;
    UPROPERTY()
    TObjectPtr<UMeshComponent> FactoryVideo;
    UPROPERTY()
    TObjectPtr<UMeshComponent> FactoryStandby;
    UPROPERTY()
    TObjectPtr<UWidgetComponent> Screen;
    UPROPERTY()
    TObjectPtr<UWidgetInteractionComponent> MouseInteraction;
    UPROPERTY()
    TObjectPtr<UAudioComponent> Audio;

    TWeakObjectPtr<UCarVRDrive> Drive;
    TSharedPtr<IInputProcessor> MouseInput;
    const FBoolProperty* EngineProperty = nullptr;
    FTransform InitialPose;
    double NextSearch = 0;
    int32 Page = 0;
    int32 TrackIndex = 0;
    bool bPowered = false;
    bool bPlaying = false;
    double NextNavigationSample = 0;
    FCarNavigationDisplay Navigation;
    TArray<FCarNavigationManeuver> Maneuvers;
    int32 DisplayedSpeed = INDEX_NONE;
    int32 DisplayedGear = INDEX_NONE;
    int32 DisplayedMap = INDEX_NONE;
};
