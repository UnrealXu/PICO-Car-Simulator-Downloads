#include "CarShowroomVR.h"

#include "Camera/CameraComponent.h"
#include "CarSpatialConfigurator.h"
#include "Components/InputComponent.h"
#include "Components/SceneComponent.h"
#include "EnhancedInputComponent.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "InputAction.h"
#include "IXRTrackingSystem.h"
#include "MotionControllerComponent.h"

#if PLATFORM_ANDROID
#include "PICO_HandTrackingComponent.h"
#include "PICO_OpenXRRenderModelPMC.h"
#if !UE_BUILD_SHIPPING
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Serialization/BufferArchive.h"
#endif
#endif

namespace
{
const UInputAction* LoadShowroomAction(const TCHAR* Name)
{
    return LoadObject<UInputAction>(nullptr, *FString::Printf(TEXT("/Game/CarConfigurator/VRInput/IA_%s.IA_%s"), Name, Name));
}
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorldAndArgs SpatialAction(
    TEXT("CarSpatial.Action"),
    TEXT("Drive the showroom interactions in a development build."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (World)
        {
            for (TActorIterator<ACarShowroomVRPawn> Pawn(World); Pawn; ++Pawn)
            {
                Pawn->FindComponentByClass<UCarSpatialConfigurator>()->RunAction(Args);
                break;
            }
        }
    }));
#endif

ACarShowroomVRPawn::ACarShowroomVRPawn()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("TrackingOrigin")));
    HeadCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("HeadCamera"));
    HeadCamera->SetupAttachment(GetRootComponent());
    HeadCamera->SetRelativeLocation(FVector(0.0, 0.0, 165.0));
    HeadCamera->bLockToHmd = true;
    HeadCamera->bUsePawnControlRotation = false;
#if PLATFORM_WINDOWS
    // This showroom uses a low-intensity mobile lighting rig on both platforms.
    HeadCamera->PostProcessSettings.bOverride_AutoExposureBias = true;
    HeadCamera->PostProcessSettings.AutoExposureBias = 8.0f;
#endif

    RightAim = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightControllerAim"));
    RightAim->SetupAttachment(GetRootComponent());
    RightAim->SetTrackingMotionSource(TEXT("RightAim"));

    RightGrip = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightControllerGrip"));
    RightGrip->SetupAttachment(GetRootComponent());
    RightGrip->SetTrackingMotionSource(TEXT("RightGrip"));
    LeftGrip = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftControllerGrip"));
    LeftGrip->SetupAttachment(GetRootComponent());
    LeftGrip->SetTrackingMotionSource(TEXT("LeftGrip"));

    SpatialConfigurator = CreateDefaultSubobject<UCarSpatialConfigurator>(TEXT("SpatialConfigurator"));
    SpatialConfigurator->AddTickPrerequisiteComponent(RightAim);
    SpatialConfigurator->AddTickPrerequisiteComponent(RightGrip);
}

UMotionControllerComponent* ACarShowroomVRPawn::GetControllerAim() const
{
    return RightAim->IsTracked() ? RightAim.Get() : RightGrip.Get();
}

bool ACarShowroomVRPawn::IsTrackedHandVisible(bool bRightHand) const
{
    const USceneComponent* Hand = bRightHand ? RightHandVisual.Get() : LeftHandVisual.Get();
    return Hand && Hand->IsVisible();
}

void ACarShowroomVRPawn::SetTrackedHandVisible(bool bRightHand, bool bTracked)
{
    USceneComponent* Hand = bRightHand ? RightHandVisual.Get() : LeftHandVisual.Get();
    if (Hand && Hand->GetVisibleFlag() != bTracked)
    {
        Hand->SetVisibility(bTracked);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial hand %s tracked=%d"),
            bRightHand ? TEXT("right") : TEXT("left"), bTracked);
    }
}

void ACarShowroomVRPawn::LogControllerState() const
{
    FString LeftProfile;
    FString RightProfile;
    if (GEngine->XRSystem.IsValid())
    {
        GEngine->XRSystem->GetCurrentInteractionProfile(EControllerHand::Left, LeftProfile);
        GEngine->XRSystem->GetCurrentInteractionProfile(EControllerHand::Right, RightProfile);
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial controller L=%s tracked=%d grip=%s R=%s tracked=%d grip=%s aim=%d rotation=%s"),
        *LeftProfile, LeftGrip->IsTracked(), *LeftGrip->GetRelativeLocation().ToString(),
        *RightProfile, RightGrip->IsTracked(), *RightGrip->GetRelativeLocation().ToString(),
        RightAim->IsTracked(), *RightAim->GetRelativeRotation().ToString());
#if PLATFORM_ANDROID
    for (const bool bRight : {false, true})
    {
        const auto* Model = Cast<UOpenXRRenderModelPMCPICO>(bRight ? RightGripVisual.Get() : LeftGripVisual.Get());
        const auto* Grip = bRight ? RightGrip.Get() : LeftGrip.Get();
        const int32 Sections = Model ? Model->GetNumSections() : 0;
        const double Offset = Model ? FVector::Dist(Model->GetComponentLocation(), Grip->GetComponentLocation()) : -1.0;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial controller model side=%s source=pico_openxr sections=%d material=%s tracked=%d shown=%d offset_cm=%.1f"),
            bRight ? TEXT("right") : TEXT("left"), Sections, *GetNameSafe(Sections > 0 ? Model->GetMaterial(0) : nullptr),
            Grip->IsTracked(), Model && Model->IsVisible(), Offset);
    }
#endif
}

#if !UE_BUILD_SHIPPING
void ACarShowroomVRPawn::CheckControllerInteraction()
{
    auto* Aim = GetControllerAim();
    if (!Aim->IsTracked())
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial controller interaction tracked=0"));
        return;
    }
    const auto* Launcher = FindObject<USceneComponent>(this, TEXT("HandMenuEntry"));
    if (!Launcher || !Launcher->IsVisible())
    {
        return;
    }
    const FTransform Saved = Aim->GetComponentTransform();
    const FVector Point = Launcher->GetComponentLocation();
    const FVector Direction = (Point - Saved.GetLocation()).GetSafeNormal();
    Aim->SetWorldRotation(Direction.Rotation());
    ControllerSelect();
    Aim->SetWorldTransform(Saved);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial controller interaction tracked=1 target=menu pose_restored=1"));
}

#if PLATFORM_ANDROID
void ACarShowroomVRPawn::CaptureControllerModels()
{
    auto* Capture = NewObject<USceneCaptureComponent2D>(this);
    auto* Target = NewObject<UTextureRenderTarget2D>(Capture);
    Target->InitCustomFormat(600, 600, PF_B8G8R8A8, false);
    Capture->TextureTarget = Target;
    Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
    Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    Capture->bCaptureEveryFrame = false;
    Capture->bCaptureOnMovement = false;
    Capture->FOVAngle = 42;
    Capture->RegisterComponent();
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("ControllerValidation");
    IFileManager::Get().MakeDirectory(*Directory, true);
    for (const bool bRight : {false, true})
    {
        auto* Model = Cast<UOpenXRRenderModelPMCPICO>(bRight ? RightGripVisual.Get() : LeftGripVisual.Get());
        if (!Model || !Model->IsVisible())
        {
            continue;
        }
        Capture->ShowOnlyComponents.Reset();
        Capture->ShowOnlyComponent(Model);
        const FVector Center = Model->Bounds.Origin;
        const FVector Position = Center + (HeadCamera->GetComponentLocation() - Center).GetSafeNormal() *
            FMath::Max(25.0, Model->Bounds.SphereRadius * 3.5);
        Capture->SetWorldLocationAndRotation(Position, (Center - Position).Rotation());
        Capture->CaptureScene();
        FBufferArchive Png;
        const TCHAR* Side = bRight ? TEXT("right") : TEXT("left");
        const FString Filename = Directory / FString::Printf(TEXT("%s.png"), Side);
        const bool bSaved = FImageUtils::ExportRenderTarget2DAsPNG(Target, Png) && FFileHelper::SaveArrayToFile(Png, *Filename);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial controller image side=%s saved=%d"), Side, bSaved);
    }
    Capture->DestroyComponent();
}
#endif
#endif

void ACarShowroomVRPawn::BeginPlay()
{
    Super::BeginPlay();
    UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::LocalFloor);
#if PLATFORM_ANDROID
    if (IsLocallyControlled())
    {
        const auto CreateControllerModel = [this](FName Name, EControllerHand Side, UMotionControllerComponent* Grip)
        {
            auto* Model = NewObject<UOpenXRRenderModelPMCPICO>(this, Name);
            Model->Hand = Side;
            Model->bAutoReload = false;
            // The SDK updates the render model's own OpenXR space. Use the grip only to gate visibility.
            Model->SetupAttachment(GetRootComponent());
            Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Model->SetCanEverAffectNavigation(false);
            Model->SetCastShadow(false);
            Model->SetVisibility(false);
            Model->RegisterComponent();
            Model->AddTickPrerequisiteComponent(Grip);
            return Model;
        };
        LeftGripVisual = CreateControllerModel(TEXT("PicoLeftControllerModel"), EControllerHand::Left, LeftGrip);
        RightGripVisual = CreateControllerModel(TEXT("PicoRightControllerModel"), EControllerHand::Right, RightGrip);
        const auto CreateHand = [this](FName Name, EHandTypePICO Side)
        {
            auto* Hand = NewObject<UHandTrackingComponentPICO>(this, Name);
            Hand->SkeletonMeshType = Side;
            Hand->AutoHide = true;
            Hand->AutoScaleComponent = false;
            Hand->ApplyLocationToEveryBone = true;
            Hand->SetupAttachment(GetRootComponent());
            Hand->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Hand->SetCastShadow(false);
            Hand->SetHiddenInGame(true);
            Hand->SetVisibility(false);
            Hand->RegisterComponent();
            return Hand;
        };
        auto* LeftHand = CreateHand(TEXT("TrackedLeftHand"), EHandTypePICO::HandLeft);
        auto* RightHand = CreateHand(TEXT("TrackedRightHand"), EHandTypePICO::HandRight);
        LeftHandVisual = LeftHand;
        RightHandVisual = RightHand;
        AddTickPrerequisiteComponent(LeftHand);
        AddTickPrerequisiteComponent(RightHand);
        SpatialConfigurator->AddTickPrerequisiteComponent(LeftHand);
        SpatialConfigurator->AddTickPrerequisiteComponent(RightHand);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial hand meshes left=%d right=%d"),
            LeftHand->GetSkinnedAsset() != nullptr, RightHand->GetSkinnedAsset() != nullptr);
    }
#endif
    SpatialConfigurator->Initialize();
}

void ACarShowroomVRPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);
    PlayerInputComponent->BindKey(EKeys::Enter, IE_Pressed, SpatialConfigurator.Get(), &UCarSpatialConfigurator::Confirm);
    PlayerInputComponent->BindKey(EKeys::R, IE_Pressed, SpatialConfigurator.Get(), &UCarSpatialConfigurator::RecallWindowLayout);
#if !PLATFORM_ANDROID
    if (APlayerController* Player = Cast<APlayerController>(GetController());
        Player && !UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
    {
        Player->bShowMouseCursor = true;
        FInputModeGameAndUI InputMode;
        InputMode.SetHideCursorDuringCapture(false);
        Player->SetInputMode(InputMode);
        PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, SpatialConfigurator.Get(), &UCarSpatialConfigurator::ConfirmController);
        PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, SpatialConfigurator.Get(), &UCarSpatialConfigurator::ReleaseControllerDrag);
    }
    const auto BindDesktop = [this, PlayerInputComponent](const FKey& Key, TFunction<void()> Action)
    {
        FInputKeyBinding Binding(FInputChord(Key), IE_Pressed);
        Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [Action = MoveTemp(Action)]
        {
            if (!UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
            {
                Action();
            }
        });
        PlayerInputComponent->KeyBindings.Add(MoveTemp(Binding));
    };
    BindDesktop(EKeys::M, [this] { SpatialConfigurator->ToggleDriveMapPanel(); });
    const FKey MapKeys[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(MapKeys); ++Index)
    {
        BindDesktop(MapKeys[Index], [this, Index] { SpatialConfigurator->ChooseDesktopDriveMap(Index); });
    }
    BindDesktop(EKeys::V, [this] { SpatialConfigurator->DesktopDriveCommand('V'); });
    BindDesktop(EKeys::I, [this] { SpatialConfigurator->DesktopDriveCommand('I'); });
    BindDesktop(EKeys::F, [this] { SpatialConfigurator->DesktopDriveCommand('F'); });
    BindDesktop(EKeys::B, [this] { SpatialConfigurator->DesktopDriveCommand('B'); });
    BindDesktop(EKeys::P, [this] { SpatialConfigurator->DesktopDriveCommand('P'); });
#endif
    PlayerInputComponent->BindKey(EKeys::Gamepad_RightTrigger, IE_Pressed, this, &ACarShowroomVRPawn::ControllerSelect);
    PlayerInputComponent->BindKey(EKeys::Gamepad_RightTrigger, IE_Released, SpatialConfigurator.Get(), &UCarSpatialConfigurator::ReleaseControllerDrag);
    PlayerInputComponent->BindKey(EKeys::Gamepad_FaceButton_Bottom, IE_Pressed, this, &ACarShowroomVRPawn::ControllerRecall);
    PlayerInputComponent->BindKey(EKeys::Gamepad_FaceButton_Right, IE_Pressed, this, &ACarShowroomVRPawn::ControllerBack);
    if (auto* Enhanced = Cast<UEnhancedInputComponent>(PlayerInputComponent))
    {
        MoveRightAction = LoadShowroomAction(TEXT("MoveRight"));
        MoveForwardAction = LoadShowroomAction(TEXT("MoveForward"));
        TurnAction = LoadShowroomAction(TEXT("Turn"));
        TriggerAction = LoadShowroomAction(TEXT("Trigger"));
        for (const UInputAction* Action : {MoveRightAction.Get(), MoveForwardAction.Get(), TurnAction.Get(), TriggerAction.Get()})
        {
            if (Action)
            {
                Enhanced->BindActionValue(Action);
            }
        }
        if (const auto* Recall = LoadShowroomAction(TEXT("Recall")))
        {
            Enhanced->BindAction(Recall, ETriggerEvent::Started, this, &ACarShowroomVRPawn::ControllerRecall);
        }
        if (const auto* Back = LoadShowroomAction(TEXT("Back")))
        {
            Enhanced->BindAction(Back, ETriggerEvent::Started, this, &ACarShowroomVRPawn::ControllerBack);
        }
        UE_LOG(LogTemp, Display, TEXT("CarSpatial XR actions loaded=%d"), MoveRightAction && MoveForwardAction && TurnAction && TriggerAction);
    }
}

void ACarShowroomVRPawn::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const auto* Player = Cast<APlayerController>(GetController());
    if (!Player || !IsLocallyControlled())
    {
        return;
    }
#if PLATFORM_ANDROID
    const double Now = FPlatformTime::Seconds();
    const bool bCanLoad = Now >= NextControllerModelAttempt;
    if (bCanLoad)
    {
        NextControllerModelAttempt = Now + 1.0;
    }
    for (const bool bRight : {false, true})
    {
        auto* Model = Cast<UOpenXRRenderModelPMCPICO>(bRight ? RightGripVisual.Get() : LeftGripVisual.Get());
        if (!Model)
        {
            continue;
        }
        const auto* Grip = bRight ? RightGrip.Get() : LeftGrip.Get();
        const bool bShowController = Grip->IsTracked() && !IsTrackedHandVisible(bRight);
        if (bShowController && bCanLoad && Model->GetNumSections() == 0 && Model->TryLoadRenderModel())
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial loaded PICO runtime controller model side=%s"), bRight ? TEXT("right") : TEXT("left"));
        }
        const bool bUseModel = bShowController && Model->GetNumSections() > 0;
        Model->SetComponentTickEnabled(bUseModel);
        Model->SetVisibility(bUseModel && FVector::DistSquared(Model->GetComponentLocation(), Grip->GetComponentLocation()) < FMath::Square(40.0));
    }
#endif
    const bool bTracked = GetControllerAim()->IsTracked();
    if (bAimTracked != bTracked)
    {
        bAimTracked = bTracked;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial right controller aim tracked=%d"), bTracked);
        LogControllerState();
    }
    const auto* Enhanced = Cast<UEnhancedInputComponent>(InputComponent);
    const auto Axis = [Enhanced, Player](const UInputAction* Action, const FKey& Fallback)
    {
        const float XR = Enhanced && Action ? Enhanced->GetBoundActionValue(Action).Get<float>() : 0.f;
        return FMath::IsNearlyZero(XR) ? Player->GetInputAnalogKeyState(Fallback) : XR;
    };
    const FVector2D Move(Axis(MoveRightAction, EKeys::Gamepad_LeftX), Axis(MoveForwardAction, EKeys::Gamepad_LeftY));
    const float Turn = Axis(TurnAction, EKeys::Gamepad_RightX);
    const float Trigger = Axis(TriggerAction, EKeys::Gamepad_RightTriggerAxis);
    if (Trigger > 0.55f && !bTriggerHeld)
    {
        bTriggerHeld = true;
        ControllerSelect();
    }
    else if (Trigger < 0.30f && bTriggerHeld)
    {
        bTriggerHeld = false;
        SpatialConfigurator->ReleaseControllerDrag();
    }
    const double Magnitude = Move.Size();
    const bool bCanWalk = SpatialConfigurator->CanWalkInVR();
    const bool bStickMoved = bCanWalk && Magnitude > 0.24;
    if (bStickMoved)
    {
        if (!bMoving)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial left stick input X=%.2f Y=%.2f"), Move.X, Move.Y);
        }
        MoveInView(Move / Magnitude, 155.0 * FMath::Min(DeltaSeconds, 0.05f) * FMath::Min(1.0, (Magnitude - 0.24) / 0.76));
    }
    if (bMoving && !bStickMoved)
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial left stick released at %s"), *GetActorLocation().ToString());
    }
    bMoving = bStickMoved;
    if (bCanWalk && !bTurning && FMath::Abs(Turn) >= 0.65f)
    {
        bTurning = true;
        SnapTurn(Turn > 0 ? 30.0 : -30.0);
    }
    else if (FMath::Abs(Turn) < 0.33f)
    {
        bTurning = false;
    }
}

void ACarShowroomVRPawn::MoveInView(FVector2D Direction, double Distance)
{
    if (!SpatialConfigurator->CanWalkInVR())
    {
        return;
    }
    const FRotator Heading(0, HeadCamera->GetComponentRotation().Yaw, 0);
    const FVector Delta = Heading.RotateVector(FVector(Direction.Y, Direction.X, 0)) * Distance;
    if (SpatialConfigurator->CanMoveTo(HeadCamera->GetComponentLocation(), HeadCamera->GetComponentLocation() + Delta))
    {
        AddActorWorldOffset(Delta);
    }
}

void ACarShowroomVRPawn::SnapTurn(double Degrees)
{
    if (!SpatialConfigurator->CanWalkInVR())
    {
        return;
    }
    const FVector Eye = HeadCamera->GetComponentLocation();
    PositionView(Eye, HeadCamera->GetComponentRotation().Yaw + Degrees, false);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial snap turn %.0f at %s"), Degrees, *Eye.ToString());
}

void ACarShowroomVRPawn::PositionView(const FVector& Position, double Yaw, bool bSetHeight)
{
    AddActorWorldRotation(FRotator(0, FMath::FindDeltaAngleDegrees(HeadCamera->GetComponentRotation().Yaw, Yaw), 0));
    FVector Correction = Position - HeadCamera->GetComponentLocation();
    if (!bSetHeight)
    {
        Correction.Z = 0;
    }
    AddActorWorldOffset(Correction);
}

void ACarShowroomVRPawn::ControllerSelect()
{
    const double Now = FPlatformTime::Seconds();
    if (Now - LastSelectTime < 0.15)
    {
        return;
    }
    LastSelectTime = Now;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial controller trigger tracked=%d"), GetControllerAim()->IsTracked());
    SpatialConfigurator->ConfirmController();
}

void ACarShowroomVRPawn::ControllerRecall()
{
    UE_LOG(LogTemp, Display, TEXT("CarSpatial controller A"));
    SpatialConfigurator->RecallWindowLayout();
}

void ACarShowroomVRPawn::ControllerBack()
{
    UE_LOG(LogTemp, Display, TEXT("CarSpatial controller B"));
    SpatialConfigurator->Back();
}

ACarShowroomVRGameMode::ACarShowroomVRGameMode()
{
    DefaultPawnClass = ACarShowroomVRPawn::StaticClass();
}
