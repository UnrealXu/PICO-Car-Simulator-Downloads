#pragma once

#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "Engine/HitResult.h"
#include "GameFramework/SaveGame.h"
#include "PICO_PassthroughLayer.h"
#include "CarSpatialConfigurator.generated.h"

class ACarPicoWeather;
class UCarVRDrive;
class UCarVRCabin;
class UCarExplodedView;
class UCarGuide;
enum class ECarCabinControl : uint8;
enum class ECarDriveGear : uint8;
enum class ECarDriveMap : uint8;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UMaterialParameterCollectionInstance;
class ULevelVariantSets;
class UPointLightComponent;
class USkeletalMeshComponent;
class USceneCaptureComponent2D;
class UVariant;
class UWidgetComponent;
class UAudioComponent;
class USoundAttenuation;
class USoundBase;
class UStaticMeshComponent;
class UStaticMesh;
class UTexture2D;
class UWidgetInteractionComponent;
class UStereoLayerComponent;
class SWidget;
struct FXRHandTrackingState;

USTRUCT()
struct FCarMaterialSlot
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Component;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> Original;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> Applied;

    int32 Index = INDEX_NONE;
};

USTRUCT()
struct FCarSpatialSelection
{
    GENERATED_BODY()

    UPROPERTY(SaveGame)
    TArray<int32> Options;
};

UCLASS()
class UCarSpatialSave : public USaveGame
{
    GENERATED_BODY()

public:
    UPROPERTY(SaveGame)
    TArray<FCarSpatialSelection> Presets;
};

UCLASS()
class UCarRoomLayer : public UPassthroughLayerComponentPICO
{
    GENERATED_BODY()
public:
    void Configure(UStereoLayerShape* InShape)
    {
        Shape = InShape;
    }
};

UCLASS(ClassGroup=(XR))
class UCarSpatialConfigurator : public UActorComponent
{
    GENERATED_BODY()

public:
    UCarSpatialConfigurator();
    void Initialize();
    void Confirm();
    void ConfirmController();
    void ReleaseControllerDrag();
    void Back();
    bool CanWalkInVR() const { return !bMixedReality && !OutsideSeat.IsSet(); }
    bool CanMoveTo(const FVector& From, const FVector& To) const;
    void RecallPanels();
    void RecallPanelMenu();
    void RecallWindowLayout();
    void ToggleDriveMapPanel();
    void ChooseDesktopDriveMap(int32 Index);
    void DesktopDriveCommand(char Command);
    void RunAction(const TArray<FString>& Args);

protected:
    void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    UWidgetComponent* CreatePanel(FName Name, FIntPoint Size, bool bMenuText = false);
    void SetWindowReadabilityReference(UWidgetComponent* Window, const FVector& Eye, double BaseScale);
    void UpdateWindowReadability(const FVector& Eye);
    void CreateMoveHandle(UWidgetComponent* Window);
    void UpdateMoveHandles();
    bool CanMoveWindows() const;
    UWidgetComponent* GetMoveHandle(const FHitResult& Hit) const;
    bool GetPointerRay(FVector& Origin, FVector& Direction) const;
    void BeginWindowDrag(UWidgetComponent* Handle, const FVector& Grip, int32 Hand, double RayDistance = 0);
    void MoveGrabbedWindow(const FVector& Grip, float DeltaTime = 1.0f / 60.0f);
    void FinishWindowDrag(bool bPlace);
    void ResetWindowPositions();
    void RefreshPanels();
    TSharedRef<SWidget> BuildOptions(int32 FirstGroup, int32 LastGroup, int32 PanelIndex, const FText& Title);
    TSharedRef<SWidget> BuildPresets();
    TSharedRef<SWidget> BuildControls();
    TSharedRef<SWidget> BuildAudiCockpitControls();
    TSharedRef<SWidget> BuildDriveConfirmation();
    TSharedRef<SWidget> BuildAudiGearSelector();
    TSharedRef<SWidget> BuildDriveEventCard();
    void UpdateAudiGearSelector();
    void UpdateDriveEventCard();
    void ShowDriveEventCard(uint8 Kind);
    void HideDriveEventCard();
    void PlayCrashAudio(bool bSevere);
    void PlayGearShiftAudio();
    void PlayArrivalAudio();
    void RecoverFromTrafficCrash();
    void OpenRouteSwitchFromArrival();
    FText GetDockStatus() const;
    void SetDockToolsOpen(bool bOpen);
    void RequestDriveConfirmation(bool bEndDrive);
    TSharedRef<SWidget> BuildAudiCabinPanel();
    TSharedRef<SWidget> BuildWristMenu();
    TSharedRef<SWidget> BuildVehiclePanel();
    TSharedRef<SWidget> BuildViewPanel();
    TSharedRef<SWidget> BuildWeatherPanel();
    TSharedRef<SWidget> BuildDriveMapPanel();
    TSharedRef<SWidget> BuildExplodedPanel();
    TSharedRef<SWidget> BuildGuidePanel();
    bool CanUseGuide() const;
    bool IsGuideOpen() const;
    void ToggleGuide();
    void CloseGuide();
    void AskGuide(int32 Topic = INDEX_NONE, bool bVoice = false);
    bool IsExplodedViewOpen() const;
    bool ShowsExplodedControls() const;
    bool CanOpenExplodedView() const;
    void OpenExplodedView();
    void BeginExplodedViewClose();
    void CloseExplodedView(bool bRefresh = true, bool bResetWindows = true);
    void SetExplodedStage(int32 Stage);
    void UpdateExplodedView(float DeltaTime);
    UTexture2D* GetGalleryTexture(FName Name);
    bool SelectDriveMap(ECarDriveMap Map);
    void ToggleWeatherPanel();
    void SelectWeather(int32 Index);
    void ToggleVehiclePanel();
    void ToggleViewPanel();
    void SetFrameRatePriority(bool bEnabled);
    float ApplyRenderProfile();
    void TakePhoto();
    void ToggleAudio();
    void RunVehicleAction(int32 Index, bool bForReset = false);
    bool IsEngineOn() const;
    bool IsRoofAnimating() const;
    FVector GetIgnitionPosition() const;
    void UpdateIgnitionTouch(const FXRHandTrackingState& Left, const FXRHandTrackingState& Right);
    void PlayIgnitionAudio(bool bRunning);
#if PLATFORM_ANDROID
    void PlayAudiHorn();
#endif
    void StopEngineAudio();
    void StartEngineIdleAudio();
    void GoToView(int32 Index);
    void SelectComparisonModel(bool bShowYu7);
    bool IsYu7Comparison() const;
    TOptional<FTransform> GetAudiCockpitMenuAnchor() const;
    bool UsesAudiExteriorLayout() const;
    bool IsAudiWheelView() const;
    double FitAudiExteriorWindow(const UWidgetComponent* Window, const FVector& Eye, const FVector& Position,
        const FRotator& Rotation, double Scale) const;
    void SetYu7Power(bool bReady);
    bool CanStartYu7EasyDrive() const;
    bool StartYu7EasyDrive();
    void UpdateYu7Display();
    void ExitSeat();
    bool SelectDriveGear(ECarDriveGear Gear);
    void ActivateCabinControl(ECarCabinControl Control, bool bLower);
    void EndDrive();
    void RestartDriveAtStart();
    void ResetDriveSession(const FText& Message, bool bResetTraffic);
    void FinishDriveRearReset();
    void SetCabinLighting(bool bEnabled);
    void UpdateCabinLighting();
    void UpdateCabinLightPose();
    void UpdateCabinMeshDetail();
    void UpdateWheelMeshDetail(bool bCloseup);
    void ApplyCabinMaterials();
    void RestoreCabinMaterials();
    enum class EMirror : uint8 { Center, Left, Right, Count };
    struct FMirrorView
    {
        TWeakObjectPtr<USceneCaptureComponent2D> Capture;
        FTransform LastPose = FTransform::Identity;
        double LastTime = -1.0;
#if !UE_BUILD_SHIPPING
        int32 Frames = 0;
#endif
    };
    UMaterialInstanceDynamic* CreateLiveRearview(EMirror Mirror, UStaticMeshComponent& Face);
    void UpdateLiveRearview();
    void StopLiveRearview();
    FMirrorView MirrorViews[static_cast<int32>(EMirror::Count)];
    int32 NextMirror = 0;
    FTimerHandle RearviewCaptureTimer;
    void SetVehicleClothActive(bool bActive);
    void SetVehiclePoseTickEnabled(bool bEnabled);
    void UpdateExteriorOcclusion();
    void UpdateRearCompartmentVisibility();
    void SetRearCompartmentVisible(bool bVisible);
    void ConfirmPointer(UWidgetInteractionComponent* Interaction, const FVector& Origin, const FVector& Direction,
        bool bDrivingWeatherOnly = false, bool bUseStableFocus = false);
    void ClickSpatialWidget(UWidgetInteractionComponent& Interaction, const FHitResult& Hit);
    void UpdateGazeFeedback(bool bUsingEyeAim, double Now);
    void UpdatePanelMotion(float DeltaTime);
    void KeepImmersiveBarAboveFloor(UWidgetComponent* Bar);
    void TriggerPanelPinchPulse(UWidgetComponent* Panel, const FVector2D& Pixel);
    void DrawInteractionFeedback(UWidgetComponent* Panel);
    bool IsAudiDriving() const;
    bool ShouldShowAudiWelcome() const;
    void SetAudiOptionsOpen(bool bOpen);
    TSharedRef<SWidget> BuildAudiOptionTabs();
    void PlaySpatialFeedback(bool bConfirm, const FHitResult& Hit);
#if !UE_BUILD_SHIPPING
    void CheckSpatialFeedback();
#endif
    FHitResult TraceMoveHandle(const FVector& Origin, const FVector& Direction) const;
    FHitResult TracePanel(const FVector& Origin, const FVector& Direction) const;
    void UpdateControllerPointer();
    TSharedRef<SWidget> BuildOption(int32 Group, int32 Index, UVariant* Variant, FVector2D Size);
    bool Select(int32 Group, int32 Index);
    void SavePreset();
    void RestorePreset(int32 Index);
    void SetMixedReality(bool bEnable);
    void PlaceCar();
    void PlaceVehicleAt(FVector Location);
    AActor* GetMRVehicle() const;
    FBox GetMRVehicleBounds() const;
    FVector GetMRVehiclePivot(const FBox& Bounds);
    void RestoreMRVehiclePose();
    void ApplyMRVehiclePose(const FTransform& GroundPose, const FVector& LocalPivot);
    double GetMRVehicleScale() const;
    void SetMRVehicleScale(double Scale);
    void RotateMRVehicle(double Degrees);
    bool BeginMRVehicleGrab(const FVector& Origin, const FVector& Direction, int32 Hand, const FVector& Grip);
    void UpdateMRVehicleHandGrab(const FVector (&Grips)[2], uint8 Tracked, uint8 Pinched, uint8 Pressed, float DeltaTime);
    void MoveMRVehicleGrab(const FVector& Grip);
    void EndMRVehicleGrab();
    bool GetAim(FVector& Origin, FVector& Direction) const;
    bool IsAudiXRCockpit() const;
    bool UsesAudiCockpitTouch() const;
    void ResetCockpitTouch();
    void UpdateCockpitTouch(const FXRHandTrackingState& Left, const FXRHandTrackingState& Right);
#if !UE_BUILD_SHIPPING
    UWidgetComponent* GetCockpitTestPanel(FName Target) const;
    void CheckCockpitGaze(FName Target, FVector2D Pixel, bool bLeft);
#endif
    void UpdateMenuEntry(bool bHeadRelative);
    void UpdateCockpitHint(const FVector& Eye, const FVector& Aim, double Now);
    void ToggleWorldPanels();
    void UpdateHandInput(float DeltaTime, FVector Origin, FVector Direction);
    void ProcessHandInput(const FVector& Origin, const FVector& Direction,
        const FXRHandTrackingState& Left, const FXRHandTrackingState& Right, bool bCabinGesture = false, float DeltaTime = 0);
    void UpdateWristMenu(float DeltaTime, const FXRHandTrackingState& Left);
    void CloseWristMenu();
    void ShowWristPage(int32 Page, int32 Group = 0);
    void ActivateWristAction(int32 Index, const TFunction<void()>& Action);
#if !UE_BUILD_SHIPPING
    void CheckCockpitTouch(FName Target, FVector2D Pixel, bool bLeft);
    void CheckCabinWrist();
    void CheckWristMenu(bool bRight);
    void ReadWristTestHands(FXRHandTrackingState& Left, FXRHandTrackingState& Right, FVector& Origin, FVector& Direction);
    void CheckCabinControls();
    void CheckWindowDrag();
    void CheckMRVehicleGrab();
#endif
    void FindCar();
    void ApplyMobileMeshes(AActor& Actor);
    void ApplyWheelFinishes();
    void RestoreWheelFinishes();
    void BatchMobileHorizon();
    void SetMobileHorizonBatched(bool bBatched);

    UPROPERTY(Transient)
    TMap<TObjectPtr<UStaticMesh>, TObjectPtr<UStaticMesh>> MobileMeshes;

    TArray<TWeakObjectPtr<UStaticMeshComponent>> HorizonSources;
    TArray<TWeakObjectPtr<UStaticMeshComponent>> HorizonBatches;

    UPROPERTY(Transient)
    TMap<TObjectPtr<UStaticMeshComponent>, TObjectPtr<UStaticMesh>> CabinOriginalMeshes;

    UPROPERTY(Transient)
    TMap<TObjectPtr<UStaticMeshComponent>, TObjectPtr<UStaticMesh>> WheelOriginalMeshes;

    UPROPERTY(Transient)
    TArray<FCarMaterialSlot> CabinMaterialSlots;

    UPROPERTY(Transient)
    TArray<FCarMaterialSlot> WheelMaterialSlots;

    UPROPERTY(Transient)
    TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> WheelFinishCache;

    UPROPERTY(Transient)
    TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> CabinMaterialCache;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialParameterCollectionInstance> CabinPoseParameters;

    UPROPERTY(Transient)
    TObjectPtr<ULevelVariantSets> Variants;

    UPROPERTY(Transient)
    TObjectPtr<AActor> Vehicle;

    UPROPERTY(Transient)
    TObjectPtr<UCarSpatialSave> Saved;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UWidgetComponent>> Panels;

    UPROPERTY()
    TMap<FName, TObjectPtr<UTexture2D>> GalleryTextures;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UWidgetComponent>> MoveHandles;

    struct FWindowDrag
    {
        UWidgetComponent* Handle;
        FTransform Original;
        FVector FirstGrip;
        double Gain;
        double RayDistance;
        int32 Hand;
        bool bMoved = false;
        float TrackingGap = 0.0f;
        FVector FilteredMotion = FVector::ZeroVector;
        TOptional<FTransform> DockOriginal;
    };
    TOptional<FWindowDrag> WindowDrag;
    TSet<TWeakObjectPtr<UWidgetComponent>> PlacedWindows;
    struct FWindowReadability
    {
        double BaseScale;
        double ReferenceDistance;
    };
    TMap<TWeakObjectPtr<UWidgetComponent>, FWindowReadability> WindowReadability;
    struct FPanelMotion
    {
        float OpenAlpha = 1.0f;
        float OpenVelocity = 0.0f;
        float LastAppliedAlpha = 1.0f;
        float HoverStrength = 0.0f;
        float PinchPulse = 0.0f;
        FVector2D HoverUV = FVector2D(-10.0, -10.0);
        double TargetScale = 0.0;
        bool bWasVisible = false;
    };
    TMap<TWeakObjectPtr<UWidgetComponent>, FPanelMotion> PanelMotion;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> SpatialGlassMaterial;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> SpatialRayMaterial;

    TOptional<FTransform> Yu7DisplayDefault;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetInteractionComponent> Pointer;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetInteractionComponent> ControllerPointer;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> HandMenuEntry;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> IgnitionMarker;
    FText CockpitHint;
    FName PendingCockpitHint;
    double CockpitHintSince = 0.0;
    double NextCockpitHintUpdate = 0.0;

    UPROPERTY()
    TObjectPtr<UCarVRCabin> Cabin;

    UPROPERTY(Transient)
    TObjectPtr<UCarExplodedView> ExplodedView;

    UPROPERTY(Transient)
    TObjectPtr<UCarGuide> Guide;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> ExplodedBadge;

    UPROPERTY()
    TObjectPtr<UCarVRDrive> Drive;

    UPROPERTY(Transient)
    TObjectPtr<UCarVRDrive> AudiDrive;

    UPROPERTY(Transient)
    TObjectPtr<UCarVRDrive> Yu7Drive;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> Yu7DriveDisplay;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> AudiGearSelector;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> DriveEventCard;

    enum class EDriveEventCard : uint8 { None, Crash, Arrival };
    EDriveEventCard ActiveDriveEventCard = EDriveEventCard::None;
    bool bArrivalCardDismissed = false;
    int32 GearSelectorDisplayedGear = INDEX_NONE;
    int32 GearSelectorDisplayedMode = INDEX_NONE;
    bool bGearSelectorDisplayedEngine = false;
    bool bGearSelectorDisplayedGrab = false;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> IgnitionLeader;

    UPROPERTY(Transient)
    TObjectPtr<UAudioComponent> EngineIdleAudio;

    UPROPERTY(Transient)
    TObjectPtr<UAudioComponent> EngineTransitionAudio;

    UPROPERTY()
    TObjectPtr<USoundBase> AudiHornWave;

    UPROPERTY()
    TObjectPtr<USoundAttenuation> AudiHornAttenuation;

    TWeakObjectPtr<UAudioComponent> PlayingAudiHorn;

    UPROPERTY()
    TObjectPtr<USoundBase> SpatialHoverAudio;

    UPROPERTY()
    TObjectPtr<USoundBase> SpatialConfirmAudio;

#if PLATFORM_ANDROID
    struct FSystemUICue
    {
        TArray<int16> Samples;
        int32 SampleRate = 0;
    };

    FSystemUICue SystemHoverCue;
    FSystemUICue SystemConfirmCue;
#endif

    UPROPERTY()
    TObjectPtr<USoundAttenuation> SpatialFeedbackAttenuation;

    TWeakPtr<SWidget> PendingGazeWidget;
    TWeakObjectPtr<UWidgetComponent> PendingGazePanel;
    TWeakPtr<SWidget> AnnouncedGazeWidget;
    TWeakObjectPtr<UWidgetComponent> AnnouncedGazePanel;
    FVector2D AnnouncedGazePixel = FVector2D::ZeroVector;
    double GazeWidgetSince = 0.0;
    double GazeTargetLastSeen = 0.0;
    double NextGazeFeedback = 0.0;
    TWeakPtr<SWidget> StableGazeWidget;
    FHitResult StableGazeHit;
    FVector StableGazeLocalPoint = FVector::ZeroVector;
    double StableGazeTime = -1.0;
    bool bShowroomStart = true;
    bool bAudiDrivingLayout = false;
    bool bGuideResizeRequested = false;
    int32 AudiOptionsPage = 0;
    TMap<TWeakObjectPtr<UWidgetComponent>, TPair<float, double>> QuickRedraws;
#if !UE_BUILD_SHIPPING
    int32 SpatialHoverPlayed = 0;
    int32 SpatialConfirmPlayed = 0;
#endif

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> WristMenu;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> ControllerRay;

    UPROPERTY(Transient)
    TObjectPtr<UStereoLayerComponent> Passthrough;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UPointLightComponent>> CabinLights;

    TWeakObjectPtr<ACarPicoWeather> Weather;
    FCarSpatialSelection Current;
    FTransform ShowroomTransform;
    FTransform RoomTrackingOrigin;
    TOptional<FTransform> MixedRealityTransform;
    TOptional<FVector> MRVehiclePivots[2];
    struct FMRVehicleGrab
    {
        FTransform Basis;
        FVector LocalPivot;
        FVector FirstGrip;
        double Gain;
        double RayDistance;
        int32 Hand;
        double HandSpan = 0;
        FVector LastHorizontalAxis = FVector::ZeroVector;
        double TurnRadians = 0;
        bool bSecondHandJoined = false;
        float TranslationHold = 0;
    };
    TOptional<FMRVehicleGrab> MRVehicleGrab;
    FText Status;
    TOptional<FTransform> OutsideSeat;
    bool bDriverSeated = false;
    bool bYu7Ready = false;
    bool bYu7BrakeWasPinched = false;
    FText Yu7DisplayText;
    double NextYu7DisplayUpdate = 0.0;
    bool bWheelCloseup = false;
    int32 PreviousEngineRPM = 0;
    TOptional<FTransform> OutsideVR;
    float CabinLightScale = 0.0f;
    FVector CabinLightOrigin = FVector::ZeroVector;
    FVector CabinLightForward = FVector::ZeroVector;
    FTimerHandle VehicleClothIdleTimer;
    FTimerHandle VehiclePoseIdleTimer;
    FTimerHandle PrepareDriveRouteTimer;
    FTimerHandle RearCompartmentTimer;
    FTimerHandle EngineIdleTimer;
    FTimerHandle DriveRearResetTimer;
    FTimerHandle CrashCardDelayTimer;
    double TrunkResetSettlesAt = 0.0;
    bool bResettingDriveRear = false;
    TOptional<FVector> PreviousIgnitionTip[2];
    bool bIgnitionTouchReady[2] = {};
    double LastIgnitionTouch = -100.0;
    TArray<TWeakObjectPtr<USkeletalMeshComponent>> VehiclePoseMeshes;
    TArray<TWeakObjectPtr<UStaticMeshComponent>> RearCompartmentMeshes;
    uint16 OpenVehicleActions = 0;
    double DoorCommandTime[2] = {-100.0, -100.0};
    bool bWorldPanelsRequested = false;
    bool bVehiclePanelVisible = false;
    bool bCabinInteriorVisible = false;
    bool bViewPanelVisible = false;
    bool bExteriorOptionsVisible = false;
    uint8 HiddenExteriorOptions = 0;
    bool bDockToolsOpen = false;
    enum class EDriveConfirmation : uint8 { None, Restart, End };
    EDriveConfirmation DriveConfirmation = EDriveConfirmation::None;
    bool bCabinPanelsCollapsed = false;
    bool bWeatherPanelVisible = false;
    bool bDriveMapPanelVisible = false;
    int32 DriveMapPreview = 1;
    int32 GalleryViewIndex = INDEX_NONE;
    bool bMuted = false;
    bool bPlacingVehicle = false;
    bool bPanelsReady = false;
    bool bMixedReality = false;
    bool bHandPinched[2] = {true, true};
    struct FCockpitFinger
    {
        TOptional<FVector> PreviousTipInCar;
        TWeakObjectPtr<UWidgetComponent> PressedPanel;
        uint8 ArmedPanels = 0;
    };
    FCockpitFinger CockpitFingers[2];
    int32 WristOwner = INDEX_NONE;
    int32 WristPage = 0;
    int32 WristGroup = 0;
    int32 WristPageOffset = 0;
    bool bWristRefresh = false;
    float WristRaiseSeconds = 0.0f;
    float WristLowerSeconds = 0.0f;
#if !UE_BUILD_SHIPPING
    TArray<FVector> BenchmarkRoute;
    double BenchmarkEndTime = 0.0;
    bool bFastRoadValidation = false;
    bool bBenchmarkRightHandOnly = false;
    bool bWristTestRight = false;
    bool bWristTestBoth = false;
    bool bWristTestConfig = false;
    bool bWristTestScene = false;
    bool bWristTestSceneOpened = false;
    bool bWristPreview = false;
    float WristTestSeconds = -1.0f;
    int32 WristTestClicks = 0;
    int32 WristTestActions = 0;
    bool bWristTestOpened = false;
    bool bWristTestLocked = false;
    bool bWristTestFollowed = false;
    bool bWristTestKeptDuringLoss = false;
    bool bWristTestTouchIgnored = false;
    FVector WristTestMenuStart = FVector::ZeroVector;
    bool bLoggedEyeAim = false;
    int32 CockpitTouchClicks = 0;
#endif
    FVector MenuAnchorEye = FVector::ZeroVector;
    FVector MenuAnchorForward = FVector::ForwardVector;
    bool bMenuAnchorSeated = false;
    bool bMenuAnchorViewsOpen = false;
    bool bMenuAnchorGuideOpen = false;
    bool bMenuEntryCockpitAnchored = false;
    bool bRefreshPanels = false;
    bool bFrameRatePriority = !PLATFORM_ANDROID;
    bool bGPUPerformanceHintSent = false;
    bool bReduceMovingCabinGeometry = false;
    bool bInRoadTunnel = false;
};
