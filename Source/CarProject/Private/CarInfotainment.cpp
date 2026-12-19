#include "CarInfotainment.h"
#include "CarDriveMap.h"

#include "CarSpatialStyle.h"
#include "CarVRDrive.h"
#include "Algo/BinarySearch.h"
#include "Components/AudioComponent.h"
#include "Components/MeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Components/WidgetInteractionComponent.h"
#include "EngineUtils.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SViewport.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/CompositeFont.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "MediaPlayer.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"
#include "Sound/SoundBase.h"
#include "Input/Events.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

#if !UE_BUILD_SHIPPING
#include "Camera/CameraActor.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include "UObject/StructOnScope.h"
#endif

#define LOCTEXT_NAMESPACE "CarInfotainment"

namespace
{
constexpr int32 ScreenWidth = 760;
constexpr int32 ScreenHeight = 360;
const FLinearColor& Ink = CarSpatialStyle::NightInk;
const FLinearColor& Muted = CarSpatialStyle::NightSecondaryInk;
const FLinearColor& Accent = CarSpatialStyle::NightAccent;
const FSlateRoundedBoxBrush Card(FLinearColor::White, 25.0f);
const FSlateRoundedBoxBrush ActiveTab(FLinearColor(FColor(77, 103, 139)), 19);

FSlateFontInfo ScreenFont(int32 Size)
{
    static const auto Font = MakeShared<FCompositeFont>(NAME_None,
        FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf"),
        EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
    return FSlateFontInfo(Font, Size);
}

constexpr double NavigationSampleInterval = 1.0 / 8.0;
constexpr double NavigationEndApproach = 8600.0;
const FLinearColor NavigationRoute(FColor(71, 219, 182));

FText TunnelName(ECarDriveMap Map)
{
    return Map == ECarDriveMap::Mountain ? LOCTEXT("NavMountainTunnel", "观景隧道")
        : LOCTEXT("NavCoastTunnel", "滨海隧道");
}

FText InstructionFor(ECarNavigationCue Cue, ECarDriveMap Map)
{
    switch (Cue)
    {
    case ECarNavigationCue::LeftBend: return LOCTEXT("NavLeft", "前方左弯");
    case ECarNavigationCue::RightBend: return LOCTEXT("NavRight", "前方右弯");
    case ECarNavigationCue::EnterTunnel:
        return FText::Format(LOCTEXT("NavEnterTunnel", "进入{0}"), TunnelName(Map));
    case ECarNavigationCue::ExitTunnel:
        return FText::Format(LOCTEXT("NavExitTunnel", "驶出{0}"), TunnelName(Map));
    case ECarNavigationCue::Crossing: return LOCTEXT("NavCrossing", "前方镇区路口");
    case ECarNavigationCue::Finish: return LOCTEXT("NavFinish", "终点停车区");
    case ECarNavigationCue::Arrived: return LOCTEXT("NavArrived", "已到终点");
    case ECarNavigationCue::ReturnToRoad: return LOCTEXT("NavOffRoad", "请返回道路");
    case ECarNavigationCue::TurnAround: return LOCTEXT("NavTurnAround", "请驶向终点");
    default: return LOCTEXT("NavStraight", "沿当前道路行驶");
    }
}

FText FormatMeters(int32 Meters)
{
    if (Meters < 1000)
    {
        return FText::Format(LOCTEXT("NavMeters", "{0} 米"), FText::AsNumber(Meters));
    }
    FNumberFormattingOptions Format;
    Format.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
    return FText::Format(LOCTEXT("NavKilometers", "{0} 公里"), FText::AsNumber(Meters * 0.001, &Format));
}

void CollectManeuvers(const FCarDriveRoute& Route, TArray<FCarNavigationManeuver>& Out)
{
    for (const FCarRoadTunnel& Tunnel : Route.Tunnels)
    {
        Out.Add({Tunnel.Entrance, ECarNavigationCue::EnterTunnel});
        Out.Add({Tunnel.Exit, ECarNavigationCue::ExitTunnel});
    }
    for (double Crossing : Route.Crossings)
    {
        Out.Add({Crossing, ECarNavigationCue::Crossing});
    }
    Out.Add({Route.Length(), ECarNavigationCue::Finish});

    double LastBend = 0.0;
    for (double Station = FCarDriveRoute::StagingCm + 4000.0; Station < Route.Length() - NavigationEndApproach;
        Station += 2000.0)
    {
        if (Station - LastBend < 12000.0 || Route.IsTunnelAt(Station, 15000.0, 6000.0) ||
            Route.Crossings.ContainsByPredicate([Station](double Crossing) { return FMath::Abs(Station - Crossing) < 4500.0; }))
        {
            continue;
        }
        const FVector Before = Route.Sample(Station - 3000.0).Tangent.GetSafeNormal2D();
        const FVector After = Route.Sample(Station + 3000.0).Tangent.GetSafeNormal2D();
        const double Bend = FVector::CrossProduct(Before, After).Z;
        if (FMath::Abs(Bend) >= 0.105)
        {
            Out.Add({Station, Bend > 0.0 ? ECarNavigationCue::RightBend : ECarNavigationCue::LeftBend});
            LastBend = Station;
        }
    }
    Out.Sort([](const FCarNavigationManeuver& A, const FCarNavigationManeuver& B) { return A.Station < B.Station; });
}

class SRouteMap : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SRouteMap) {}
        SLATE_ARGUMENT(TArray<FVector>, Route)
        SLATE_ATTRIBUTE(const FCarDriveRoute*, DriveRoute)
        SLATE_ARGUMENT(const FCarNavigationDisplay*, Navigation)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Route = Args._Route;
        DriveRoute = Args._DriveRoute;
        Navigation = Args._Navigation;
        SetClipping(EWidgetClipping::ClipToBounds);
    }

    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(410, 180); }

    virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
    {
        static const FSlateRoundedBoxBrush MapFill(FLinearColor::White, 18.0f);
        FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(), &MapFill, ESlateDrawEffect::None,
            FLinearColor(FColor(34, 55, 61)));
        const FVector2D Size = Geometry.GetLocalSize();
        const FCarDriveRoute* OpenRoute = DriveRoute.Get(nullptr);
        const FVector Heading = Navigation->Heading;
        const FVector Right = FVector::CrossProduct(FVector::UpVector, Heading);
        const FVector2D Marker(Size.X * 0.5, Size.Y * 0.74);
        const double Scale = OpenRoute ? 0.016 : 0.022;
        const auto Project = [&](const FVector& Point)
        {
            const FVector Relative = Point - Navigation->Position;
            return Marker + FVector2D(Relative | Right, -(Relative | Heading)) * Scale;
        };
        const auto DrawLine = [&](int32 AtLayer, TArray<FVector2D> Points, FLinearColor Color, float Thickness)
        {
            FSlateDrawElement::MakeLines(Elements, AtLayer, Geometry.ToPaintGeometry(), MoveTemp(Points),
                ESlateDrawEffect::None, Color, true, Thickness);
        };
        TArray<FVector2D> Path;
        TArray<FVector2D> Lane;
        if (OpenRoute)
        {
            const double Start = FMath::Max(0.0, Navigation->Station - 19000.0);
            const double End = FMath::Min(OpenRoute->Length(), Navigation->Station + 19000.0);
            for (double Distance = Start; ; Distance = FMath::Min(Distance + 1000.0, End))
            {
                const FCarRoadSample Sample = OpenRoute->Sample(Distance);
                const FVector Side = FVector::CrossProduct(FVector::UpVector, Sample.Tangent.GetSafeNormal2D());
                Path.Add(Project(Sample.Center));
                Lane.Add(Project(Sample.Center + Side * FCarDriveRoute::PlayerLaneCm));
                if (Distance >= End)
                {
                    break;
                }
            }
            for (double Crossing : OpenRoute->Crossings)
            {
                if (Crossing >= Start && Crossing <= End)
                {
                    const FCarRoadSample Sample = OpenRoute->Sample(Crossing);
                    const FVector Side = FVector::CrossProduct(FVector::UpVector, Sample.Tangent.GetSafeNormal2D());
                    DrawLine(Layer + 1, {Project(Sample.Center - Side * 3400.0),
                        Project(Sample.Center + Side * 3400.0)}, FLinearColor(FColor(131, 153, 158)), 11);
                }
            }
        }
        else
        {
            for (const FVector& Point : Route)
            {
                Path.Add(Project(Point));
            }
            if (!Route.IsEmpty())
            {
                Path.Add(Project(Route[0]));
            }
        }
        const FLinearColor Road(FColor(168, 186, 189));
        DrawLine(Layer + 2, Path, FLinearColor(FColor(63, 86, 92)), OpenRoute ? 30 : 22);
        DrawLine(Layer + 3, Path, Road, OpenRoute ? 25 : 17);
        DrawLine(Layer + 4, OpenRoute ? MoveTemp(Lane) : MoveTemp(Path), NavigationRoute, 6);
        static const FSlateRoundedBoxBrush MarkerBrush(FLinearColor::White, 16.0f);
        if (OpenRoute && Navigation->NextStation >= 0.0 && Navigation->Cue != ECarNavigationCue::Arrived)
        {
            const FVector2D Point = Project(OpenRoute->Sample(Navigation->NextStation).Center);
            if (Point.X > 10 && Point.X < Size.X - 10 && Point.Y > 10 && Point.Y < Size.Y - 10)
            {
                FSlateDrawElement::MakeBox(Elements, Layer + 4,
                    Geometry.ToPaintGeometry(FVector2f(12, 12), FSlateLayoutTransform(FVector2f(Point - FVector2D(6, 6)))),
                    &MarkerBrush, ESlateDrawEffect::None, NavigationRoute);
            }
        }
        FSlateDrawElement::MakeBox(Elements, Layer + 5,
            Geometry.ToPaintGeometry(FVector2f(32, 32), FSlateLayoutTransform(FVector2f(Marker - FVector2D(16, 16)))),
            &MarkerBrush, ESlateDrawEffect::None, FLinearColor(FColor(16, 43, 46)));
        DrawLine(Layer + 6, {Marker + FVector2D(-8, 5), Marker + FVector2D(0, -9), Marker + FVector2D(8, 5)},
            NavigationRoute, 4);
        return Layer + 6;
    }

private:
    TArray<FVector> Route;
    TAttribute<const FCarDriveRoute*> DriveRoute;
    const FCarNavigationDisplay* Navigation = nullptr;
};

enum class EScreenGlyph { Dashboard, Audio, Vehicle, Play, Pause, Straight, LeftBend, RightBend, Tunnel, Crossing, Destination };

class SScreenGlyph : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SScreenGlyph) : _Glyph(EScreenGlyph::Dashboard), _Color(Ink) {}
        SLATE_ATTRIBUTE(EScreenGlyph, Glyph)
        SLATE_ATTRIBUTE(FLinearColor, Color)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args) { Glyph = Args._Glyph; Color = Args._Color; }
    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(34, 34); }

    virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out,
        int32 Layer, const FWidgetStyle&, bool) const override
    {
        const FVector2D Size = Geo.GetLocalSize();
        const auto Line = [&](TArray<FVector2D> P)
        {
            for (FVector2D& Point : P) { Point *= Size / 34.0; }
            FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), MoveTemp(P), ESlateDrawEffect::None,
                Color.Get(), true, 3.7f);
        };
        switch (Glyph.Get())
        {
        case EScreenGlyph::Dashboard:
            Line({{3,5},{31,5},{31,29},{3,29},{3,5}});
            Line({{19,5},{19,29}});
            Line({{19,17},{31,17}});
            break;
        case EScreenGlyph::Audio:
            Line({{13,24},{13,8},{28,4},{28,20},{24,24},{19,23},{19,20},{24,17},{28,17}});
            Line({{13,24},{9,28},{4,27},{4,24},{9,21},{13,21}});
            break;
        case EScreenGlyph::Vehicle:
            Line({{3,24},{3,16},{8,13},{11,7},{24,7},{27,14},{31,17},{31,24},{3,24}});
            Line({{7,24},{7,29}}); Line({{27,24},{27,29}});
            Line({{8,17},{12,17}}); Line({{22,17},{26,17}});
            break;
        case EScreenGlyph::Play:
            Line({{11,6},{27,17},{11,28},{11,6}});
            break;
        case EScreenGlyph::Pause:
            Line({{11,7},{11,27}}); Line({{23,7},{23,27}});
            break;
        case EScreenGlyph::Straight:
            Line({{17,29},{17,5}}); Line({{9,13},{17,5},{25,13}});
            break;
        case EScreenGlyph::LeftBend:
            Line({{21,29},{21,18},{10,7}}); Line({{10,17},{10,7},{20,7}});
            break;
        case EScreenGlyph::RightBend:
            Line({{13,29},{13,18},{24,7}}); Line({{14,7},{24,7},{24,17}});
            break;
        case EScreenGlyph::Tunnel:
            Line({{5,27},{5,15},{9,8},{17,5},{25,8},{29,15},{29,27}});
            Line({{17,30},{17,21}});
            break;
        case EScreenGlyph::Crossing:
            Line({{17,5},{17,29}}); Line({{5,17},{29,17}});
            break;
        case EScreenGlyph::Destination:
            Line({{9,29},{9,5},{26,5},{26,18},{9,18}});
            break;
        }
        return Layer;
    }

private:
    TAttribute<EScreenGlyph> Glyph;
    TAttribute<FLinearColor> Color;
};

class FCarScreenMouseInput : public IInputProcessor
{
public:
    explicit FCarScreenMouseInput(UCarInfotainment* InHmi) : Hmi(InHmi) {}
    virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
    virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent& Event) override
    {
        return Event.GetUserIndex() == 0 && Event.GetEffectingButton() == EKeys::LeftMouseButton && Hmi.IsValid() && Hmi->ClickFromMouse(Event.GetScreenSpacePosition());
    }
private:
    TWeakObjectPtr<UCarInfotainment> Hmi;
};
}

bool UCarInfotainment::DoesSupportWorldType(EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UCarInfotainment::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UCarInfotainment, STATGROUP_Tickables);
}

void UCarInfotainment::FindScreen()
{
    UWorld* World = GetWorld();
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (!It->GetClass()->GetName().StartsWith(TEXT("BP_AudiA5")))
        {
            continue;
        }
        for (UMeshComponent* Part : TInlineComponentArray<UMeshComponent*>(*It))
        {
            if (Part->GetFName() == TEXT("SM_HMI")) { FactoryVideo = Part; }
            if (Part->GetFName() == TEXT("SM_Screen")) { FactoryStandby = Part; }
        }
        if (FactoryVideo && FactoryStandby && It->GetRootComponent())
        {
            Vehicle = *It;
            break;
        }
        FactoryVideo = FactoryStandby = nullptr;
    }
    if (!Vehicle)
    {
        return;
    }

    EngineProperty = FindFProperty<FBoolProperty>(Vehicle->GetClass(), TEXT("isEngineOpen"));
    if (!EngineProperty)
    {
        return;
    }
    InitialPose = Vehicle->GetActorTransform();
    // The display aperture is measured in the factory mesh's own coordinates.
    const FVector LeftTop(68.416, -11.103, 69.274);
    const FVector Across = FVector(66.102, 7.646, 69.445) - LeftTop;
    const FVector Up = LeftTop - FVector(68.872, -10.966, 60.431);
    const FVector Normal = FVector::CrossProduct(Across, Up).GetSafeNormal();
    const FVector Center = LeftTop + (Across - Up) * 0.5 + Normal * 0.045;

    Screen = NewObject<UWidgetComponent>(Vehicle, TEXT("CarAppsScreen"));
    Screen->SetupAttachment(FactoryVideo);
    Screen->SetWidgetSpace(EWidgetSpace::World);
    Screen->SetBlendMode(EWidgetBlendMode::Opaque);
#if PLATFORM_WINDOWS
    // Compensate for the desktop showroom exposure on the emissive screen surface.
    Screen->SetTintColorAndOpacity(FLinearColor(0.22f, 0.22f, 0.22f, 1.0f));
#endif
    Screen->SetWindowFocusable(false);
    Screen->SetDrawSize(FVector2D(ScreenWidth, ScreenHeight));
    Screen->SetRedrawTime(1.0f / 20.0f);
#if PLATFORM_ANDROID
    Screen->SetManuallyRedraw(true);
    Screen->SetGenerateOverlapEvents(false);
#endif
    Screen->SetRelativeTransform(FTransform(FRotationMatrix::MakeFromXZ(Normal, Up).ToQuat(), Center,
        FVector(Across.Size() / ScreenWidth, Across.Size() / ScreenWidth, Up.Size() / ScreenHeight)));
    Screen->SetCollisionResponseToAllChannels(ECR_Ignore);
    Screen->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
    Screen->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Screen->SetSlateWidget(BuildInterface());
    Screen->SetVisibility(false);
    Screen->RegisterComponent();
    FactoryVideo->SetRenderInMainPass(false);
    FactoryVideo->SetRenderInDepthPass(false);
    FactoryVideo->SetCastShadow(false);
    FactoryVideo->SetVisibleInRayTracing(false);
    FactoryVideo->SetHiddenInGame(true);

    MouseInteraction = NewObject<UWidgetInteractionComponent>(Vehicle, TEXT("CarAppsMouse"));
    MouseInteraction->VirtualUserIndex = 7;
    MouseInteraction->InteractionSource = EWidgetInteractionSource::Custom;
    MouseInteraction->RegisterComponent();

#if !PLATFORM_ANDROID
    if (FSlateApplication::IsInitialized())
    {
        MouseInput = MakeShared<FCarScreenMouseInput>(this);
        FSlateApplication::Get().RegisterInputPreProcessor(MouseInput);
    }
#endif
    UE_LOG(LogTemp, Display, TEXT("CarHmi attached mesh=%s world=%s"), *FactoryVideo->GetName(), *GetWorld()->GetMapName());
}

void UCarInfotainment::Tick(float DeltaTime)
{
    if (!IsValid(Screen))
    {
        if (GetWorld()->GetTimeSeconds() >= NextSearch)
        {
            NextSearch = GetWorld()->GetTimeSeconds() + 0.5;
            FindScreen();
        }
        return;
    }
    if (!Drive.IsValid())
    {
        if (auto* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
        {
            Drive = Pawn->FindComponentByClass<UCarVRDrive>();
        }
    }
    const bool bOn = EngineProperty->GetPropertyValue_InContainer(Vehicle);
    if (bOn != bPowered)
    {
        SetPower(bOn);
    }
    const double Now = GetWorld()->GetRealTimeSeconds();
    if (bPowered && Page == 0 && Now >= NextNavigationSample)
    {
        NextNavigationSample = Now + NavigationSampleInterval;
        UpdateNavigation();
    }
#if PLATFORM_ANDROID
    if (bPowered && Page == 2)
    {
        const int32 Speed = Drive.IsValid() ? Drive->GetSpeedKph() : INDEX_NONE;
        const int32 Gear = Drive.IsValid() ? Drive->GetInstrumentGearIndex() : INDEX_NONE;
        if (Speed != DisplayedSpeed || Gear != DisplayedGear)
        {
            DisplayedSpeed = Speed;
            DisplayedGear = Gear;
            Screen->RequestRedraw();
        }
    }
#endif
}

void UCarInfotainment::UpdateNavigation()
{
    const UCarDriveMap* Maps = GetWorld()->GetSubsystem<UCarDriveMap>();
    const ECarDriveMap Map = Maps->GetSelected();
    const FCarDriveRoute* Route = Maps->GetRoute();
    const bool bMapChanged = DisplayedMap != static_cast<int32>(Map);
    if (bMapChanged)
    {
        DisplayedMap = static_cast<int32>(Map);
        Maneuvers.Reset();
        if (Route)
        {
            CollectManeuvers(*Route, Maneuvers);
        }
    }
    const FVector Position = Vehicle->GetActorLocation();
    const FVector Heading = -Vehicle->GetActorForwardVector().GetSafeNormal2D();
    const bool bArrived = Route && Drive.IsValid() && Drive->HasReachedRoadEnd();
    if (!bMapChanged && bArrived == (Navigation.Cue == ECarNavigationCue::Arrived) &&
        FVector::DistSquared2D(Position, Navigation.Position) < FMath::Square(50.0) &&
        (Heading | Navigation.Heading) > 0.9998)
    {
        return;
    }

    FCarNavigationDisplay View;
    View.Position = Position;
    View.Heading = Heading;
    View.CurrentRoad = Route ? UCarDriveMap::GetName(Map) : LOCTEXT("NavLoop", "盐湖试驾环线");
    if (Route)
    {
        const FCarRoadProjection Road = Route->Project(Position);
        View.Station = Road.Distance;
        View.RemainingMeters = FMath::RoundToInt((Route->Length() - FMath::Max(Road.Distance, FCarDriveRoute::StagingCm)) / 100.0);
        View.SpeedLimit = Route->GetSpeedLimitKph(Road.Distance);
        if (Route->IsTunnelAt(Road.Distance))
        {
            View.CurrentRoad = TunnelName(Map);
        }
        else if (Route->Length() - Road.Distance < NavigationEndApproach)
        {
            View.CurrentRoad = LOCTEXT("NavEndRoad", "终点停车区");
        }
        if (bArrived)
        {
            View.Cue = ECarNavigationCue::Arrived;
            View.RemainingMeters = 0;
        }
        else if (Road.Offset > Road.HalfWidth + 120.0)
        {
            View.Cue = ECarNavigationCue::ReturnToRoad;
        }
        else if ((Heading | Road.Tangent) < -0.25)
        {
            View.Cue = ECarNavigationCue::TurnAround;
        }
        else
        {
            const int32 Index = Algo::LowerBoundBy(Maneuvers, Road.Distance, &FCarNavigationManeuver::Station);
            const FCarNavigationManeuver& Next = Maneuvers[FMath::Min(Index, Maneuvers.Num() - 1)];
            View.Cue = Next.Cue;
            View.NextStation = Next.Station;
            View.NextMeters = FMath::Max(0, FMath::RoundToInt((Next.Station - Road.Distance) / 100.0));
        }
        View.RemainingDistance = FText::Format(LOCTEXT("NavRemaining", "距终点 {0}"), FormatMeters(View.RemainingMeters));
    }
    else
    {
        View.RemainingDistance = LOCTEXT("NavFreeDrive", "环线自由驾驶");
    }
    View.Instruction = InstructionFor(View.Cue, Map);
    if (View.NextMeters != INDEX_NONE)
    {
        View.NextDistance = FormatMeters(View.NextMeters);
    }
    Navigation = MoveTemp(View);
    Screen->RequestRedraw();
}

void UCarInfotainment::SetPower(bool bOn)
{
    bPowered = bOn;
    Page = 0;
    if (auto* Player = FindObject<UMediaPlayer>(nullptr,
        TEXT("/Game/CarConfigurator/Configurator/Art/HMI/HMI_MediaPlayer.HMI_MediaPlayer")))
    {
        Player->Close();
    }
    FactoryVideo->SetHiddenInGame(true);
    Screen->SetTickWhenOffscreen(bOn && !PLATFORM_ANDROID);
    Screen->SetVisibility(bOn);
    if (bOn)
    {
        DisplayedMap = INDEX_NONE;
        NextNavigationSample = 0.0;
        UpdateNavigation();
        PlayTrack(0);
        Screen->RequestRedraw();
    }
    Screen->SetCollisionEnabled(bOn ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
    FactoryStandby->SetRenderInMainPass(!bOn);
    FactoryStandby->SetRenderInDepthPass(!bOn);
    FactoryStandby->SetHiddenInGame(bOn);
    if (!bOn)
    {
        FactoryStandby->SetVisibility(true);
        FactoryStandby->SetHiddenInGame(false);
        StopMusic();
    }
    UE_LOG(LogTemp, Display, TEXT("CarHmi power=%d"), bOn);
}

namespace
{
struct FAudiRadioTrack
{
    const TCHAR* Title;
    const TCHAR* Asset;
    const TCHAR* Artist;
};
constexpr FAudiRadioTrack AudiRadio[] = {
    {TEXT("黄昏"), TEXT("SW_Radio_Dusk"), TEXT("周传雄")},
    {TEXT("海阔天空"), TEXT("SW_Radio_Boundless"), TEXT("Beyond")},
    {TEXT("曾经的你"), TEXT("SW_Radio_OnceYou"), TEXT("许巍")},
    {TEXT("奢香夫人"), TEXT("SW_Radio_SheXiang"), TEXT("凤凰传奇")},
    {TEXT("一路向北"), TEXT("SW_Radio_North"), TEXT("周杰伦")}
};
}

void UCarInfotainment::StopMusic()
{
    bPlaying = false;
    if (IsValid(Audio))
    {
        Audio->OnAudioFinishedNative.RemoveAll(this);
        Audio->Stop();
        Audio->DestroyComponent();
        Audio = nullptr;
    }
}

void UCarInfotainment::ResetDriveSession()
{
    if (bPowered && IsValid(Screen))
    {
        SetPower(false);
    }
    else
    {
        bPowered = false;
        StopMusic();
    }
    Page = TrackIndex = 0;
    DisplayedSpeed = DisplayedGear = DisplayedMap = INDEX_NONE;
    NextNavigationSample = 0.0;
    Navigation = FCarNavigationDisplay{};
    Maneuvers.Reset();
}

#if !UE_BUILD_SHIPPING
void UCarInfotainment::LogDriveSession() const
{
    UE_LOG(LogTemp, Display, TEXT("CarHmi session power=%d music=%d audio=%d track=%d page=%d"),
        bPowered, bPlaying, IsValid(Audio), TrackIndex, Page);
}

void UCarInfotainment::LogNavigation() const
{
    UE_LOG(LogTemp, Display, TEXT("CarHmi navigation power=%d page=%d map=%d station_m=%.1f remaining_m=%d next_m=%d cue=%d limit=%d road=%s heading=%s"),
        bPowered, Page, DisplayedMap, Navigation.Station / 100.0, Navigation.RemainingMeters, Navigation.NextMeters,
        int32(Navigation.Cue), Navigation.SpeedLimit, *Navigation.CurrentRoad.ToString(), *Navigation.Heading.ToString());
}
#endif

void UCarInfotainment::PlayTrack(int32 Index, float StartSeconds)
{
    if (!bPowered || Index < 0 || Index >= UE_ARRAY_COUNT(AudiRadio))
    {
        return;
    }
    const FAudiRadioTrack& Track = AudiRadio[Index];
    USoundWave* Sound = LoadObject<USoundWave>(nullptr, *FString::Printf(
        TEXT("/Game/CarConfigurator/VRCabin/CarRadio/%s.%s"), Track.Asset, Track.Asset));
    if (!Sound)
    {
        UE_LOG(LogTemp, Warning, TEXT("CarHmi radio missing %s"), Track.Asset);
        return;
    }
    StopMusic();
    TrackIndex = Index;
    Audio = UGameplayStatics::CreateSound2D(this, Sound, 0.32f, 1.0f, 0.0f, nullptr, false, false);
    if (IsValid(Audio))
    {
        Audio->OnAudioFinishedNative.AddUObject(this, &UCarInfotainment::OnTrackFinished);
        Audio->Play(StartSeconds);
        bPlaying = Audio->IsPlaying();
    }
    Screen->RequestRedraw();
    UE_LOG(LogTemp, Display, TEXT("CarHmi radio track=%d title=%s playing=%d duration=%.1f seek=%.1f"),
        TrackIndex, Track.Title, bPlaying, Sound->Duration, StartSeconds);
}

void UCarInfotainment::NextTrack()
{
    if (bPowered)
    {
        PlayTrack((TrackIndex + 1) % UE_ARRAY_COUNT(AudiRadio));
    }
}

void UCarInfotainment::OnTrackFinished(UAudioComponent* Component)
{
    if (!bPowered || !bPlaying || Audio != Component)
    {
        return;
    }
    UE_LOG(LogTemp, Display, TEXT("CarHmi radio finished track=%d"), TrackIndex);
    GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,
        [this, Finished = TWeakObjectPtr<UAudioComponent>(Component)]
        {
            if (bPowered && bPlaying && Finished.Get() == Audio)
            {
                NextTrack();
            }
        }));
}

void UCarInfotainment::ToggleAudio()
{
    if (!bPowered)
    {
        return;
    }
    if (!IsValid(Audio))
    {
        PlayTrack(TrackIndex);
        return;
    }
    bPlaying = !bPlaying;
    Audio->SetPaused(!bPlaying);
    UE_LOG(LogTemp, Display, TEXT("CarHmi audio=%d"), bPlaying);
    Screen->RequestRedraw();
}

TSharedRef<SWidget> UCarInfotainment::BuildInterface()
{
    const auto Text = [](FText Value, int32 Size, FLinearColor Color)
    {
        return SNew(STextBlock).Text(Value).Font(ScreenFont(Size)).ColorAndOpacity(Color);
    };
    const auto PlaybackButton = [this]()
    {
        return SNew(SButton).ButtonStyle(&CarSpatialStyle::NightButton()).HAlign(HAlign_Center).VAlign(VAlign_Center)
            .OnHovered_Lambda([this] { Screen->RequestRedraw(); })
            .OnUnhovered_Lambda([this] { Screen->RequestRedraw(); })
            .ToolTipText_Lambda([this] { return bPlaying ? LOCTEXT("Pause", "暂停") : LOCTEXT("Play", "播放"); })
            .OnClicked_Lambda([this] { ToggleAudio(); return FReply::Handled(); })
            [
                SNew(SBox).WidthOverride(35).HeightOverride(35)
                [
                    SNew(SScreenGlyph).Color(Accent)
                    .Glyph_Lambda([this] { return bPlaying ? EScreenGlyph::Pause : EScreenGlyph::Play; })
                ]
            ];
    };
    const auto MediaLabel = [&](int32 Size)
    {
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [SNew(STextBlock).Font(ScreenFont(Size)).ColorAndOpacity(Ink)
                .Text_Lambda([this] { return FText::FromString(AudiRadio[TrackIndex].Title); })]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
            [
                SNew(STextBlock).Font(ScreenFont(22)).ColorAndOpacity(Muted)
                .Text_Lambda([this] { return bPlaying ? FText::FromString(AudiRadio[TrackIndex].Artist) : LOCTEXT("RadioPaused", "已暂停"); })
            ];
    };
    const auto NextButton = [this, &Text]()
    {
        return SNew(SButton).ButtonStyle(&CarSpatialStyle::NightButton()).HAlign(HAlign_Center).VAlign(VAlign_Center)
            .OnHovered_Lambda([this] { Screen->RequestRedraw(); })
            .OnUnhovered_Lambda([this] { Screen->RequestRedraw(); })
            .OnClicked_Lambda([this] { NextTrack(); return FReply::Handled(); })
            [Text(LOCTEXT("RadioNext", "下一首"), 22, Accent)];
    };
    const auto RoutePage = SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(0.60f).Padding(0, 0, 10, 0)
        [
            SNew(SOverlay)
            + SOverlay::Slot()
            [
                SNew(SRouteMap).Route(UCarVRDrive::GetRouteCenterline(InitialPose))
                .DriveRoute_Lambda([this] { return GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute(); })
                .Navigation(&Navigation)
            ]
            + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(14, 14)
            [
                SNew(SBorder).BorderImage(&Card).BorderBackgroundColor(FLinearColor(FColor(20, 40, 44)))
                .Padding(FMargin(13, 5))
                [
                    SNew(STextBlock).Font(ScreenFont(25)).ColorAndOpacity(Ink)
                    .Text_Lambda([this] { return Navigation.CurrentRoad; })
                ]
            ]
            + SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0, 0, 12, 12)
            [
                SNew(SBorder).BorderImage(&Card).BorderBackgroundColor(FLinearColor(FColor(20, 40, 44)))
                .Padding(FMargin(13, 6))
                .Visibility_Lambda([this] { return Navigation.SpeedLimit > 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                [
                    SNew(STextBlock).Font(ScreenFont(21)).ColorAndOpacity(Ink)
                    .Text_Lambda([this] { return FText::Format(LOCTEXT("NavLimit", "限速 {0}"), Navigation.SpeedLimit); })
                ]
            ]
        ]
        + SHorizontalBox::Slot().FillWidth(0.40f)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().FillHeight(0.59f).Padding(0, 0, 0, 9)
            [
                SNew(SBorder).BorderImage(&Card).BorderBackgroundColor(CarSpatialStyle::NightCard)
                .Padding(FMargin(15, 12))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().VAlign(VAlign_Center)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 9, 0)
                        [
                            SNew(SBox).WidthOverride(36).HeightOverride(36)
                            [
                                SNew(SScreenGlyph).Color(NavigationRoute).Glyph_Lambda([this]
                                {
                                    switch (Navigation.Cue)
                                    {
                                    case ECarNavigationCue::LeftBend: return EScreenGlyph::LeftBend;
                                    case ECarNavigationCue::RightBend: return EScreenGlyph::RightBend;
                                    case ECarNavigationCue::EnterTunnel:
                                    case ECarNavigationCue::ExitTunnel: return EScreenGlyph::Tunnel;
                                    case ECarNavigationCue::Crossing: return EScreenGlyph::Crossing;
                                    case ECarNavigationCue::Finish:
                                    case ECarNavigationCue::Arrived: return EScreenGlyph::Destination;
                                    default: return EScreenGlyph::Straight;
                                    }
                                })
                            ]
                        ]
                        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                        [
                            SNew(STextBlock).Font(ScreenFont(33)).ColorAndOpacity(NavigationRoute)
                            .Text_Lambda([this] { return Navigation.NextDistance.IsEmpty()
                                ? LOCTEXT("NavAhead", "道路引导") : Navigation.NextDistance; })
                        ]
                    ]
                    + SVerticalBox::Slot().FillHeight(1).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).Font(ScreenFont(27)).ColorAndOpacity(Ink)
                        .Text_Lambda([this] { return Navigation.Instruction; })
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Font(ScreenFont(22)).ColorAndOpacity(Muted)
                        .Text_Lambda([this] { return Navigation.RemainingDistance; })
                    ]
                ]
            ]
            + SVerticalBox::Slot().FillHeight(0.41f)
            [
                SNew(SBorder).BorderImage(&Card).BorderBackgroundColor(CarSpatialStyle::NightCard)
                .Padding(FMargin(16, 12))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()[Text(LOCTEXT("InCarMusic", "车载音乐"), 22, Muted)]
                    + SVerticalBox::Slot().FillHeight(1).VAlign(VAlign_Center)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[MediaLabel(25)]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                        [SNew(SBox).WidthOverride(62).HeightOverride(62)[PlaybackButton()]]
                    ]
                ]
            ]
        ];

    const auto AudioPage = SNew(SBorder).BorderImage(&Card).BorderBackgroundColor(CarSpatialStyle::NightCard)
        .Padding(FMargin(30, 20))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[MediaLabel(42)]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [SNew(SBox).WidthOverride(153).HeightOverride(90)[PlaybackButton()]]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)
            [SNew(SBox).WidthOverride(123).HeightOverride(90)[NextButton()]]
        ];

    const auto VehiclePage = SNew(SBorder).BorderImage(&Card).BorderBackgroundColor(CarSpatialStyle::NightCard)
        .Padding(FMargin(28, 18))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[Text(LOCTEXT("EngineOn", "发动机已启动"), 30, Accent)]
            + SVerticalBox::Slot().FillHeight(1).VAlign(VAlign_Center)
            [
                SNew(STextBlock).Font(ScreenFont(52)).ColorAndOpacity(Ink)
                .Text_Lambda([this]
                {
                    return Drive.IsValid()
                        ? FText::Format(INVTEXT("{0}    {1} km/h"), Drive->GetInstrumentGear(), Drive->GetSpeedKph())
                        : LOCTEXT("Showroom", "展车模式");
                })
            ]
        ];

    const FText Tabs[] = {LOCTEXT("Dashboard", "总览"), LOCTEXT("Audio", "媒体"), LOCTEXT("Vehicle", "车辆")};
    const EScreenGlyph Icons[] = {EScreenGlyph::Dashboard, EScreenGlyph::Audio, EScreenGlyph::Vehicle};
    const auto Dock = SNew(SVerticalBox);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Tabs); ++Index)
    {
        Dock->AddSlot().FillHeight(1).Padding(0, Index == 0 ? 0.0f : 8.0f, 0, 0)
        [
            SNew(SButton).ButtonStyle(&CarSpatialStyle::NightButton()).HAlign(HAlign_Center).VAlign(VAlign_Center)
            .OnHovered_Lambda([this] { Screen->RequestRedraw(); })
            .OnUnhovered_Lambda([this] { Screen->RequestRedraw(); })
            .OnClicked_Lambda([this, Index]
            {
                Page = Index;
                Screen->RequestRedraw();
                UE_LOG(LogTemp, Display, TEXT("CarHmi page=%d"), Page);
                return FReply::Handled();
            })
            [
                SNew(SBorder).BorderImage_Lambda([this, Index]
                    { return Page == Index ? &ActiveTab : &CarSpatialStyle::Clear; })
                .Padding(FMargin(11, 6))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(SBox).WidthOverride(34).HeightOverride(34)
                        [
                            SNew(SScreenGlyph).Glyph(Icons[Index])
                            .Color_Lambda([this, Index]{ return Page == Index ? Accent : Ink; })
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 4, 0, 0)
                    [Text(Tabs[Index], 21, Ink)]
                ]
            ]
        ];
    }
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
        .BorderBackgroundColor(CarSpatialStyle::NightSurface).Padding(FMargin(12))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)
            [SNew(SBox).WidthOverride(86)[Dock]]
            + SHorizontalBox::Slot().FillWidth(1)
            [
                SNew(SWidgetSwitcher).WidgetIndex_Lambda([this]{ return Page; })
                + SWidgetSwitcher::Slot()[RoutePage]
                + SWidgetSwitcher::Slot()[AudioPage]
                + SWidgetSwitcher::Slot()[VehiclePage]
            ]
        ];
}

UWidgetComponent* UCarInfotainment::GetPoweredScreen() const
{
    return bPowered ? Screen.Get() : nullptr;
}

bool UCarInfotainment::ClickFromMouse(const FVector2D& DesktopPosition)
{
    auto* Player = GetWorld()->GetFirstPlayerController();
    UGameViewportClient* Client = GetWorld()->GetGameViewport();
    if (!bPowered || !Player || !Client || !Client->Viewport)
    {
        return false;
    }
    const auto View = Client->GetGameViewportWidget();
    if (!View.IsValid())
    {
        return false;
    }
    const FGeometry& Geometry = View->GetCachedGeometry();
    const FVector2D Size = Geometry.GetLocalSize();
    if (Size.X <= 0 || Size.Y <= 0 || !Geometry.IsUnderLocation(DesktopPosition))
    {
        return false;
    }
    const FVector2D Pixel = Geometry.AbsoluteToLocal(DesktopPosition) * FVector2D(Client->Viewport->GetSizeXY()) / Size;
    FVector Origin, Direction;
    return Player->DeprojectScreenPositionToWorld(Pixel.X, Pixel.Y, Origin, Direction) && SendClick(Origin, Direction);
}

bool UCarInfotainment::SendClick(const FVector& Origin, const FVector& Direction)
{
    if (!bPowered || !Screen || !MouseInteraction)
    {
        return false;
    }
    const FTransform Pose = Screen->GetComponentTransform();
    const FVector Normal = Pose.GetUnitAxis(EAxis::X);
    const double Facing = FVector::DotProduct(Direction, Normal);
    if (Facing >= -0.05)
    {
        return false;
    }
    const double Distance = FVector::DotProduct(Pose.GetLocation() - Origin, Normal) / Facing;
    if (Distance <= 0.0 || Distance > 150.0)
    {
        return false;
    }
    const FVector Point = Origin + Direction * Distance;
    FVector2D Pixel;
    Screen->GetLocalHitLocation(Point, Pixel);
    if (Pixel.X < 0 || Pixel.X >= ScreenWidth || Pixel.Y < 0 || Pixel.Y >= ScreenHeight)
    {
        return false;
    }

    FHitResult Hit;
    Hit.Component = Screen;
    Hit.bBlockingHit = true;
    Hit.Distance = Distance;
    Hit.Location = Hit.ImpactPoint = Point;
    Hit.TraceStart = Origin;
    Hit.TraceEnd = Point;
    MouseInteraction->SetCustomHitResult(Hit);
    MouseInteraction->TickComponent(0.0f, LEVELTICK_All, &MouseInteraction->PrimaryComponentTick);
    if (!MouseInteraction->IsOverInteractableWidget())
    {
        return false;
    }
    MouseInteraction->PressPointerKey(EKeys::LeftMouseButton);
    MouseInteraction->ReleasePointerKey(EKeys::LeftMouseButton);
    return true;
}

void UCarInfotainment::Deinitialize()
{
    if (MouseInput && FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().UnregisterInputPreProcessor(MouseInput);
        MouseInput.Reset();
    }
    StopMusic();
    Super::Deinitialize();
}

#undef LOCTEXT_NAMESPACE

#if !UE_BUILD_SHIPPING
void UCarInfotainment::CheckMusic()
{
    const bool bAutoplay = bPowered && bPlaying && IsValid(Audio) && TrackIndex == 0;
    if (!bAutoplay)
    {
        UE_LOG(LogTemp, Error, TEXT("CarHmi radio validation autoplay=0"));
        return;
    }
    Page = 1;
    Screen->RequestRedraw();
    FTimerHandle ClickTimer;
    GetWorld()->GetTimerManager().SetTimer(ClickTimer, FTimerDelegate::CreateWeakLambda(this, [this]
    {
        const FVector Target = Screen->GetComponentTransform().TransformPosition(FVector(0, ScreenWidth * 0.5 - 658.0, 0));
        const FVector Normal = Screen->GetForwardVector();
        const bool bClicked = SendClick(Target + Normal * 30.0, -Normal);
        const bool bManual = bClicked && bPlaying && TrackIndex == 1;
        bool bRemainingTracks = true;
        for (int32 Index = 2; Index < UE_ARRAY_COUNT(AudiRadio); ++Index)
        {
            NextTrack();
            bRemainingTracks &= bPlaying && TrackIndex == Index;
        }
        NextTrack();
        const bool bWrap = bPlaying && TrackIndex == 0;
        const USoundBase* PlayingSound = IsValid(Audio) ? Audio->Sound : nullptr;
        if (PlayingSound)
        {
            PlayTrack(0, FMath::Max(0.0f, PlayingSound->GetDuration() - 1.2f));
        }
        FTimerHandle CheckTimer;
        GetWorld()->GetTimerManager().SetTimer(CheckTimer, FTimerDelegate::CreateWeakLambda(this,
            [this, bManual, bRemainingTracks, bWrap]
            {
                UE_LOG(LogTemp, Display, TEXT("CarHmi radio validation autoplay=1 next=%d remaining=%d wrap=%d auto_next=%d"),
                    bManual, bRemainingTracks, bWrap, bPlaying && TrackIndex == 1);
            }), 5.0f, false);
    }), 0.4f, false);
}

void UCarInfotainment::Check(bool bDesktop)
{
    UWorld* World = GetWorld();
    if (!Screen)
    {
        FindScreen();
    }
    auto* Player = World->GetFirstPlayerController();
    if (!Screen || !Player || (bDesktop && World->GetTimeSeconds() < 21.0f))
    {
        if (World->GetTimeSeconds() < 35.0f)
        {
            FTimerHandle Search;
            World->GetTimerManager().SetTimer(Search,
                FTimerDelegate::CreateWeakLambda(this, [this, bDesktop] { Check(bDesktop); }), 0.6f, false);
        }
        else
        {
            UE_LOG(LogTemp, Error, TEXT("CarHmi check no screen or player"));
        }
        return;
    }
    ACameraActor* TestCamera = nullptr;
    if (bDesktop)
    {
        const FVector Center = Screen->GetComponentLocation();
        const FVector Seat = Center + Screen->GetForwardVector() * 61.0
            + Screen->GetRightVector() * 34.0 + Screen->GetUpVector() * 15.0;
        const FVector Aim = Center + Screen->GetUpVector() * 3.0;
        TestCamera = World->SpawnActor<ACameraActor>(Seat, (Aim - Seat).Rotation());

        Player->SetViewTarget(TestCamera);
        UE_LOG(LogTemp, Display, TEXT("CarHmi desktop screen=%s factory=%s seat=%s"), *Center.ToString(),
            *FactoryVideo->GetComponentTransform().ToHumanReadableString(), *Seat.ToString());
    }

    const auto ToggleEngine = [this]
    {
        UFunction* Function = Vehicle->FindFunction(TEXT("StartAnimation"));
        const auto* Animation = Function ? FindFProperty<FByteProperty>(Function, TEXT("Animation")) : nullptr;
        const auto* Rate = Function ? FindFProperty<FDoubleProperty>(Function, TEXT("SpeedScale")) : nullptr;
        if (Animation && Animation->Enum && Rate)
        {
            FStructOnScope Params(Function);
            Animation->SetPropertyValue_InContainer(Params.GetStructMemory(), uint8(Animation->Enum->GetValueByNameString(TEXT("NewEnumerator2"))));
            Rate->SetPropertyValue_InContainer(Params.GetStructMemory(), bPowered ? -1.0 : 1.0);
            Vehicle->ProcessEvent(Function, Params.GetStructMemory());
        }
    };
    if (!EngineProperty->GetPropertyValue_InContainer(Vehicle))
    {
        ToggleEngine();
    }
    FTimerHandle Test;
    World->GetTimerManager().SetTimer(Test, FTimerDelegate::CreateWeakLambda(this, [this, bDesktop, ToggleEngine, TestCamera, Player]
    {
        const FVector Origin = Screen->GetComponentLocation() + Screen->GetForwardVector() * 58.0;
        const auto Click = [this, Origin, bDesktop, Player](double X, double Y)
        {
            const FVector Point = Screen->GetComponentTransform().TransformPosition(
                FVector(0, ScreenWidth * 0.5 - X, ScreenHeight * 0.5 - Y));
            if (bDesktop)
            {
                auto* Client = GetWorld()->GetGameViewport();
                const auto View = Client ? Client->GetGameViewportWidget() : nullptr;
                FVector2D Projected;
                if (View.IsValid() && Client->Viewport && Player->ProjectWorldLocationToScreen(Point, Projected))
                {
                    const auto& Geometry = View->GetCachedGeometry();
                    const FVector2D Local = Projected * Geometry.GetLocalSize() / FVector2D(Client->Viewport->GetSizeXY());
                    return ClickFromMouse(Geometry.LocalToAbsolute(Local));
                }
                return false;
            }
            return SendClick(Origin, (Point - Origin).GetSafeNormal());
        };
        FHitResult Trace;
        GetWorld()->LineTraceSingleByChannel(Trace, Origin,
            Screen->GetComponentLocation() - Screen->GetForwardVector() * 3.0, ECC_GameTraceChannel1);
        const bool bRoute = bPowered && Screen->IsVisible() && Page == 0;
        if (bDesktop)
        {
            Player->SetViewTarget(TestCamera);
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("CarHmi44-PC-Route.png"), false, false);
        }

        struct FChecks
        {
            FTimerHandle Timer;
            bool Results[7] = {};
            int32 Step = 0;
        };
        const auto State = MakeShared<FChecks>();
        GetWorld()->GetTimerManager().SetTimer(State->Timer, FTimerDelegate::CreateWeakLambda(this,
            [this, Click, bRoute, Trace, bDesktop, ToggleEngine, State, Player, TestCamera]
        {
            if (bDesktop) { Player->SetViewTarget(TestCamera); }
            switch (State->Step)
            {
            case 0:
                State->Results[6] = Click(698, 280) && !bPlaying;
                break;
            case 1:
                State->Results[5] = Click(698, 280) && bPlaying && IsValid(Audio);
                State->Results[0] = Click(53, 180) && Page == 1;
                if (bDesktop)
                {
                    FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("CarHmi44-PC-Media.png"), false, false);
                }
                break;
            case 2:
                State->Results[2] = Click(518, 180) && !bPlaying;
                break;
            case 3:
                State->Results[1] = Click(518, 180) && bPlaying && IsValid(Audio);
                break;
            case 4:
                State->Results[3] = Click(53, 292) && Page == 2;
                break;
            case 5:
                if (bDesktop)
                {
                    FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("CarHmi44-PC-Vehicle.png"), false, false);
                }
                break;
            default:
                State->Results[4] = Click(53, 68) && Page == 0;
                UE_LOG(LogTemp, Display, TEXT("CarHmi check route=%d trace=%d media=%d play=%d pause=%d vehicle=%d home=%d split_play=%d split_pause=%d"),
                    bRoute, Trace.GetComponent() == Screen, State->Results[0], State->Results[1], State->Results[2],
                    State->Results[3], State->Results[4], State->Results[5], State->Results[6]);
                GetWorld()->GetTimerManager().ClearTimer(State->Timer);
                if (!bDesktop)
                {
                    ToggleEngine();
                }
                return;
            }
            ++State->Step;
        }), 0.4f, true);
    }), 1.2f, false);
}

static FAutoConsoleCommandWithWorld GCheckCarHmi(TEXT("CarHmi.Check"), TEXT("Validate the original in-car screen and app controls"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (World && World->IsGameWorld())
        {
            if (auto* Hmi = World->GetSubsystem<UCarInfotainment>())
            {
                Hmi->Check(!PLATFORM_ANDROID);
            }
        }
    }));
#endif
