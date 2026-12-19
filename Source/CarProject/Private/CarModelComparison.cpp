#include "CarModelComparison.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Fonts/CompositeFont.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "CarModelComparison"

bool UCarModelComparison::Show(AActor* FactoryCar, bool bShowYu7)
{
    if (!IsValid(FactoryCar))
    {
        return false;
    }
    if (bShowYu7 == bYu7)
    {
        return true;
    }
    if (bShowYu7)
    {
        if (!Yu7Actor)
        {
#if PLATFORM_ANDROID
            constexpr const TCHAR* Yu7MeshPath = TEXT("/Game/CarConfigurator/VehicleComparison/YU7/Mobile/SM_YU7_Mobile.SM_YU7_Mobile");
#else
            constexpr const TCHAR* Yu7MeshPath = TEXT("/Game/CarConfigurator/VehicleComparison/YU7/SM_YU7.SM_YU7");
#endif
            UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Yu7MeshPath);
            const bool bDriveRig = GetWorld()->GetMapName().EndsWith(TEXT("CarConfigurator_VR"));
            static const TCHAR* const Parts[] = {TEXT("Body"), TEXT("Steering"), TEXT("FrontLeft"), TEXT("FrontRight"), TEXT("RearLeft"), TEXT("RearRight")};
            UStaticMesh* DriveMeshes[UE_ARRAY_COUNT(Parts)] = {};
            if (Mesh && bDriveRig)
            {
                for (int32 Index = 0; Index < UE_ARRAY_COUNT(Parts); ++Index)
                {
                    DriveMeshes[Index] = LoadObject<UStaticMesh>(nullptr, *FString::Printf(
                        TEXT("/Game/CarConfigurator/VehicleComparison/YU7/Mobile/Drive/SM_Yu7Drive%s.SM_Yu7Drive%s"), Parts[Index], Parts[Index]));
                    if (!DriveMeshes[Index])
                    {
                        UE_LOG(LogTemp, Error, TEXT("YU7 drive part unavailable: %s"), Parts[Index]);
                        return false;
                    }
                }
            }
            if (!Mesh || !(Yu7Actor = GetWorld()->SpawnActor<AActor>()))
            {
                return false;
            }
            USceneComponent* Root = NewObject<USceneComponent>(Yu7Actor, TEXT("Yu7DriveRoot"));
            Root->SetMobility(EComponentMobility::Movable);
            Yu7Actor->SetRootComponent(Root);
            Root->RegisterComponent();
            const auto AddMesh = [this](FName Name, UStaticMesh* PartMesh, USceneComponent* Parent)
            {
                UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Yu7Actor, Name);
                Component->SetMobility(EComponentMobility::Movable);
                Component->SetupAttachment(Parent);
                Component->SetStaticMesh(PartMesh);
                Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Component->RegisterComponent();
                return Component;
            };
            Yu7Body = AddMesh(TEXT("Yu7Body"), bDriveRig ? DriveMeshes[0] : Mesh, Root);
            const FBoxSphereBounds Bounds = Mesh->GetBounds();
            const FQuat Orientation = FRotator(0, 90, 0).Quaternion();
            const FVector MeshFloor(Bounds.Origin.X, Bounds.Origin.Y, Bounds.Origin.Z - Bounds.BoxExtent.Z);
            Yu7Body->SetRelativeTransform(FTransform(Orientation, FVector(117, 0, -30.5) - Orientation.RotateVector(MeshFloor)));
            if (bDriveRig)
            {
                for (int32 Index = 1; Index < UE_ARRAY_COUNT(Parts); ++Index)
                {
                    AddMesh(FName(*FString::Printf(TEXT("Yu7%s"), Parts[Index])), DriveMeshes[Index], Yu7Body);
                }
            }
            UE_LOG(LogTemp, Display, TEXT("CarComparison mesh=%s slots=%d drive_rig=%d"),
                *Yu7Body->GetStaticMesh()->GetName(), Yu7Body->GetNumMaterials(), bDriveRig);
        }
        Audi = FactoryCar;
        bAudiWasHidden = FactoryCar->IsHidden();
        bAudiHadCollision = FactoryCar->GetActorEnableCollision();
        AlignYu7(FactoryCar->GetActorTransform());
        FactoryCar->SetActorHiddenInGame(true);
        FactoryCar->SetActorEnableCollision(false);
        Yu7Actor->SetActorHiddenInGame(false);
    }
    else
    {
        Yu7Actor->SetActorHiddenInGame(true);
        if (AActor* Original = Audi.Get())
        {
            Original->SetActorHiddenInGame(bAudiWasHidden);
            Original->SetActorEnableCollision(bAudiHadCollision);
        }
    }
    bYu7 = bShowYu7;
    UE_LOG(LogTemp, Display, TEXT("CarComparison model=%s audi_hidden=%d yu7_hidden=%d"),
        bYu7 ? TEXT("yu7") : TEXT("a5"), FactoryCar->IsHidden(), Yu7Actor->IsHidden());
    return true;
}

void UCarModelComparison::AlignYu7(const FTransform& FactoryPose)
{
    if (Yu7Actor)
    {
        Yu7Actor->SetActorTransform(FactoryPose);
    }
}

FTransform UCarModelComparison::GetYu7ModelTransform() const
{
    return Yu7Body ? Yu7Body->GetComponentTransform() : FTransform::Identity;
}

bool UCarModelComparison::GetYu7View(int32 Index, FVector& Location, FRotator& Rotation) const
{
    // Source asset points toward local +Y. The left-hand driver sits at +X.
    const FVector Positions[] = {
        {390, 560, 165}, {650, 0, 146}, {0, 665, 140}, {176, 168, 54},
        {355, -610, 165}, {39, -18, 129}, {-39, -18, 129}, {0, -53, 135}
    };
    if (!bYu7 || !Yu7Actor || Index < 0 || Index >= UE_ARRAY_COUNT(Positions))
    {
        return false;
    }
    const FTransform Pose = GetYu7ModelTransform();
    Location = Pose.TransformPosition(Positions[Index]);
    const FVector Aim = Index >= 5 ? FVector(0, 1, -0.11) : FVector(0, 0, 79) - Positions[Index];
    Rotation = Pose.TransformVectorNoScale(Aim).Rotation();
    return true;
}

bool UCarModelComparison::SetDesktopModel(bool bShowYu7)
{
    if (!DesktopOverlay)
    {
        return false;
    }
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (!Player)
    {
        return false;
    }
    AActor* FactoryCar = Audi.Get();
    if (!FactoryCar)
    {
        for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        {
            if (It->GetClass()->GetFName() == TEXT("BP_AudiA5_C"))
            {
                FactoryCar = *It;
                break;
            }
        }
    }
    if (bShowYu7 && !bYu7)
    {
        PreviousDesktopView = Player->GetViewTarget();
    }
    if (!Show(FactoryCar, bShowYu7))
    {
        return false;
    }
    if (bShowYu7)
    {
        return SetDesktopView(0);
    }
    if (AActor* Restore = PreviousDesktopView.Get())
    {
        Player->SetViewTarget(Restore);
        PreviousDesktopView.Reset();
    }
    return true;
}

bool UCarModelComparison::SetDesktopView(int32 Index)
{
    FVector Location;
    FRotator Rotation;
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (!Player || !GetYu7View(Index, Location, Rotation))
    {
        return false;
    }
    if (!DesktopCamera)
    {
        DesktopCamera = GetWorld()->SpawnActor<ACameraActor>();
    }
    if (!DesktopCamera)
    {
        return false;
    }
    DesktopCamera->GetCameraComponent()->SetFieldOfView(Index >= 5 ? 94.0f : 61.0f);
    DesktopCamera->SetActorLocationAndRotation(Location, Rotation);
    Player->SetViewTarget(DesktopCamera);
    UE_LOG(LogTemp, Display, TEXT("CarComparison desktop view=%d at %s"), Index, *Location.ToString());
    return true;
}

void UCarModelComparison::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    if (!World.GetMapName().EndsWith(TEXT("CarConfigurator_Main")) || World.GetNetMode() == NM_DedicatedServer)
    {
        return;
    }
    UGameViewportClient* Viewport = World.GetGameViewport();
    if (!Viewport)
    {
        return;
    }
    static const TSharedRef<FCompositeFont> Typeface = MakeShared<FCompositeFont>(NAME_None,
        FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
    const FSlateFontInfo Font(Typeface, 15);
    auto Bar = SNew(SHorizontalBox);
    auto Add = [this, &Bar, &Font](const FText& Text, const FOnClicked& Click, bool bYu7Only)
    {
        Bar->AddSlot().AutoWidth().Padding(3, 0)
        [
            SNew(SButton).OnClicked(Click).ContentPadding(FMargin(11, 5))
            .Visibility_Lambda([this, bYu7Only]
            {
                return !bYu7Only || bYu7 ? EVisibility::Visible : EVisibility::Collapsed;
            })
            [SNew(STextBlock).Font(Font).Text(Text)]
        ];
    };
    const auto ModelButton = [this](bool bSelectYu7)
    {
        return FOnClicked::CreateWeakLambda(this, [this, bSelectYu7]
        {
            SetDesktopModel(bSelectYu7);
            return FReply::Handled();
        });
    };
    Add(LOCTEXT("Audi", "奥迪 A5"), ModelButton(false), false);
    Add(LOCTEXT("Yu7", "小米 YU7"), ModelButton(true), false);
    const FText Views[] = {LOCTEXT("Exterior", "车外"), LOCTEXT("Side", "侧面"),
        LOCTEXT("Rear", "车尾"), LOCTEXT("Driver", "主驾"), LOCTEXT("Passenger", "副驾")};
    const int32 Indices[] = {0, 1, 4, 5, 6};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Views); ++Index)
    {
        Add(Views[Index], FOnClicked::CreateWeakLambda(this, [this, View = Indices[Index]]
        {
            SetDesktopView(View);
            return FReply::Handled();
        }), true);
    }
    DesktopOverlay = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0, 15)
        [SNew(SBorder).Padding(6).BorderBackgroundColor(FLinearColor(0.046f, 0.067f, 0.09f, 0.9f))[Bar]];
    Viewport->AddViewportWidgetContent(DesktopOverlay.ToSharedRef(), 70);
}

void UCarModelComparison::Deinitialize()
{
    if (DesktopOverlay && GetWorld() && GetWorld()->GetGameViewport())
    {
        GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(DesktopOverlay.ToSharedRef());
    }
    DesktopOverlay.Reset();
    Super::Deinitialize();
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorldAndArgs CompareDesktopModel(TEXT("CarComparison.Model"), TEXT("Choose a5 or yu7."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (World && Args.Num() == 1 && (Args[0] == TEXT("yu7") || Args[0] == TEXT("a5")))
        {
            World->GetSubsystem<UCarModelComparison>()->SetDesktopModel(Args[0] == TEXT("yu7"));
        }
    }));
static FAutoConsoleCommandWithWorldAndArgs CompareDesktopView(TEXT("CarComparison.View"), TEXT("Select a YU7 comparison angle."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (World && Args.Num() == 1 && Args[0].IsNumeric())
        {
            World->GetSubsystem<UCarModelComparison>()->SetDesktopView(FCString::Atoi(*Args[0]));
        }
    }));
static FAutoConsoleCommandWithWorld CompareDesktopSmoke(TEXT("CarComparison.Smoke"), TEXT("Validate the desktop comparison after streaming starts."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (!World)
        {
            return;
        }
        UCarModelComparison* Comparison = World->GetSubsystem<UCarModelComparison>();
        const TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
        const TSharedRef<int32> Attempts = MakeShared<int32>(25);
        World->GetTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Comparison, [Comparison, Handle, Attempts]
        {
            if (Comparison->SetDesktopModel(true))
            {
                const bool bDriver = Comparison->SetDesktopView(5);
                const bool bPassenger = Comparison->SetDesktopView(6);
                const bool bReturned = Comparison->SetDesktopModel(false);
                UE_LOG(LogTemp, Display, TEXT("CarComparison desktop smoke driver=%d passenger=%d return=%d"),
                    bDriver, bPassenger, bReturned);
                Comparison->GetWorld()->GetTimerManager().ClearTimer(*Handle);
            }
            else if (--*Attempts <= 0)
            {
                UE_LOG(LogTemp, Error, TEXT("CarComparison desktop smoke could not find the showroom vehicle"));
                Comparison->GetWorld()->GetTimerManager().ClearTimer(*Handle);
            }
        }), 1.0f, true);
    }));
#endif

#undef LOCTEXT_NAMESPACE
