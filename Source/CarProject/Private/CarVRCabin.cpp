#include "CarVRCabin.h"

#include "CarVRDrive.h"
#include "Components/MeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "HeadMountedDisplayTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Brushes/SlateImageBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "ProceduralMeshComponent.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SLeafWidget.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "Sound/SoundBase.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#if !UE_BUILD_SHIPPING
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Serialization/BufferArchive.h"
#endif

namespace
{
constexpr int32 IndexTip = int32(EHandKeypoint::IndexTip);
constexpr int32 ThumbTip = int32(EHandKeypoint::ThumbTip);
constexpr float NeedleSweep = 300.0f;
const FName HeadlightIntensityParameter(TEXT("Facing Intensity (cd/m2)"));
constexpr float ShowroomHeadlightIntensity = 500.0f;

#if !PLATFORM_ANDROID
class SCarDialFace : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SCarDialFace) : _Tachometer(false) {}
        SLATE_ARGUMENT(bool, Tachometer)
        SLATE_ATTRIBUTE(bool, Powered)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        bTachometer = Args._Tachometer;
        Powered = Args._Powered;
    }
    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(512, 512); }

    virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
        int32 Layer, const FWidgetStyle&, bool) const override
    {
        static const FSlateRoundedBoxBrush FaceBrush(FLinearColor::White, 256.0f);
        static const FLinearColor FaceColor(0.012f, 0.018f, 0.026f);
        const FVector2D Size = Geometry.GetLocalSize();
        const FVector2D Center = Size * 0.5;
        const float Radius = FMath::Min(Size.X, Size.Y) * 0.5f;
        FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(), &FaceBrush,
            ESlateDrawEffect::None, FaceColor);
        const int32 MajorSteps = bTachometer ? 8 : 7;
        const int32 TotalSteps = MajorSteps * 4;
        const auto Position = [&](float Fraction, float R)
        {
            const float Angle = FMath::DegreesToRadians(NeedleSweep * Fraction);
            return Center + FVector2D(-FMath::Sin(Angle) * R, FMath::Cos(Angle) * R);
        };
        const int32 NumeralSize = bTachometer ? 43 : 37;
        const float Backlight = Powered.Get(false) ? 1.0f : 0.70f;
        const FSlateFontInfo Numeral = FCoreStyle::GetDefaultFontStyle("Bold", NumeralSize);
        const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
        for (int32 Tick = 0; Tick <= TotalSteps; ++Tick)
        {
            const float Fraction = float(Tick) / TotalSteps;
            const bool bMajor = Tick % 4 == 0;
            const FLinearColor BaseInk = bTachometer && Fraction >= 0.8125f ? FLinearColor(1, 0.17f, 0.10f)
                : bMajor ? FLinearColor(0.91f, 0.95f, 1.0f) : FLinearColor(0.55f, 0.63f, 0.70f);
            const FLinearColor Ink(BaseInk.R * Backlight, BaseInk.G * Backlight, BaseInk.B * Backlight);
            TArray<FVector2D> Mark = {Position(Fraction, Radius * 0.91f), Position(Fraction, Radius * (bMajor ? 0.79f : 0.85f))};
            FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), MoveTemp(Mark),
                ESlateDrawEffect::None, Ink, true, bMajor ? 6.0f : 3.0f);
            if (bMajor)
            {
                const FString Value = FString::FromInt((Tick / 4) * (bTachometer ? 1 : 40));
                const FVector2D Extent = Measure->Measure(Value, Numeral);
                FSlateDrawElement::MakeText(Elements, Layer + 2, Geometry.ToPaintGeometry(FVector2f(Extent),
                    FSlateLayoutTransform(FVector2f(Position(Fraction, Radius * 0.62f) - Extent * 0.5))),
                    Value, Numeral, ESlateDrawEffect::None, Ink);
            }
        }
        return Layer + 2;
    }

private:
    bool bTachometer = false;
    TAttribute<bool> Powered;
};
#endif

bool IsWindowSwitch(ECarCabinControl Id)
{
    return Id == ECarCabinControl::DriverWindow || Id == ECarCabinControl::PassengerWindow;
}
}

USceneComponent* UCarVRCabin::FindPart(FName Name) const
{
    TInlineComponentArray<USceneComponent*> Parts(Car);
    for (USceneComponent* Part : Parts)
    {
        if (Part->GetFName() == Name)
        {
            return Part;
        }
    }
    return nullptr;
}

void UCarVRCabin::Initialize(AActor* InCar, UCarVRDrive* InDrive, const FTransform& InShowroom, UWidgetComponent* InDisplay)
{
    Car = InCar;
    Drive = InDrive;
    Showroom = InShowroom;
    Display = InDisplay;
    OriginalDisplay = FindPart(TEXT("SM_gaugeDisplay"));

    GearPlate = NewObject<UWidgetComponent>(Car, TEXT("AudiGearBacklight"));
    GearPlate->SetupAttachment(Car->GetRootComponent());
    GearPlate->SetWidgetSpace(EWidgetSpace::World);
    GearPlate->SetDrawSize(FVector2D(108, 232));
    GearPlate->SetBlendMode(EWidgetBlendMode::Transparent);
    GearPlate->SetBackgroundColor(FLinearColor::Transparent);
    GearPlate->SetManuallyRedraw(true);
    GearPlate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    const FQuat PlateRotation = FRotationMatrix::MakeFromXZ(FVector(.21, -.19, 1.), FVector(0, 1, 0)).ToQuat();
    GearPlate->SetRelativeTransform(FTransform(Showroom.GetRotation().Inverse() * PlateRotation,
        Showroom.InverseTransformPosition(FVector(-6.0, -97.2, 66.0)), FVector(.039)));
    auto GearLetters = SNew(SVerticalBox);
    const FText GearText[] = {INVTEXT("P"), INVTEXT("R"), INVTEXT("N"), INVTEXT("D")};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(GearText); ++Index)
    {
        GearLetters->AddSlot().FillHeight(1).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(2, 2)
        [
            SNew(SBorder)
            .BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
            .BorderBackgroundColor_Lambda([this, Index]() -> FSlateColor
            {
                return int32(Drive->GetGear()) == Index
                    ? FLinearColor(0.95f, 0.24f, 0.12f, 0.22f)
                    : FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
            })
            .Padding(FMargin(16, 2))
            .HAlign(HAlign_Center).VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text_Lambda([this, Index, DefaultText = GearText[Index]]()
                {
                    if (Index == int32(ECarDriveGear::Drive) && Drive && Drive->GetDriveMode() == ECarDriveMode::Sport)
                    {
                        return INVTEXT("S");
                    }
                    return DefaultText;
                })
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 38))
                .ColorAndOpacity_Lambda([this, Index]() -> FSlateColor
                {
                    // Authentic Audi A5 shift-gate backlighting: soft white across all gates, crisp red-amber on engaged gear.
                    return int32(Drive->GetGear()) == Index
                        ? FLinearColor(1.0f, 0.34f, 0.18f, 1.0f)
                        : FLinearColor(0.84f, 0.90f, 0.96f, 0.52f);
                })
            ]
        ];
    }
    GearPlate->SetSlateWidget(SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
        .BorderBackgroundColor(FLinearColor(0.014f, 0.018f, 0.024f, 0.84f)).Padding(FMargin(6, 8))[GearLetters]);
    GearPlate->SetVisibility(false);
    GearPlate->RegisterComponent();

    auto ReadNeedle = [this](FNeedle& Needle, FName Name)
    {
        if (auto* Mesh = FindPart(Name); Mesh && Mesh->GetAttachParent())
        {
            Needle.Mesh = Mesh;
            Needle.OriginalRelative = Mesh->GetRelativeTransform();
            Needle.VehicleRelative = Mesh->GetComponentTransform().GetRelativeTransform(Car->GetActorTransform());
            const FTransform Pivot = Mesh->GetAttachParent()->GetComponentTransform().GetRelativeTransform(Car->GetActorTransform());
            Needle.Pivot = Pivot.GetLocation();
            Needle.Axis = Pivot.GetUnitAxis(EAxis::X);
        }
    };
    ReadNeedle(Tachometer, TEXT("SM_tachNeedle"));
    ReadNeedle(Speedometer, TEXT("SM_speedNeedle"));

#if !PLATFORM_ANDROID
    // Draw larger markings on the original dial planes behind the physical needles.
    for (int32 Index = 0; Index < 2; ++Index)
    {
        auto* Dial = NewObject<UWidgetComponent>(GetOwner());
        Dial->SetupAttachment(Car->GetRootComponent());
        Dial->SetWidgetSpace(EWidgetSpace::World);
        Dial->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Dial->SetBlendMode(EWidgetBlendMode::Masked);
        Dial->SetBackgroundColor(FLinearColor::Transparent);
        Dial->SetDrawSize(FVector2D(512, 512));
        Dial->SetRelativeScale3D(FVector(0.0205));
        Dial->SetRelativeLocationAndRotation(Showroom.InverseTransformPosition(FVector(Index == 0 ? 46.53 : 26.54, -59.22, 87.43)),
            Showroom.InverseTransformRotation(FRotator(26.0, -90, 0).Quaternion()));
        Dial->SetManuallyRedraw(true);
        Dial->SetVisibility(false);
        Dial->SetSlateWidget(SNew(SCarDialFace).Tachometer(Index == 0).Powered_Lambda([this] { return bPowered; }));
        Dial->RegisterComponent();
        DialFaces.Add(Dial);
    }
#else
    if (auto* Dial = Cast<UMeshComponent>(FindPart(TEXT("SM_dialBack"))))
    {
        FactoryDial = Dial;
        for (int32 Slot = 0; Slot < Dial->GetNumMaterials(); ++Slot)
        {
            UMaterialInterface* Original = Dial->GetMaterial(Slot);
            const auto* Dynamic = Cast<UMaterialInstanceDynamic>(Original);
            const UMaterialInterface* Authored = Dynamic ? Dynamic->Parent.Get() : Original;
            if (Authored && Authored->GetFName() == TEXT("MI_LED_White"))
            {
                if (auto* Ink = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/CarConfigurator/VRCabin/M_PicoPrintedDial.M_PicoPrintedDial")))
                {
                    DialInkSlot = Slot;
                    OriginalDialInk = Original;
                    PrintedDialInk = UMaterialInstanceDynamic::Create(Ink, this);
                }
                break;
            }
        }
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial mobile factory dial=%d printed_slot=%d"), FactoryDial.IsValid(), DialInkSlot);
#endif

    // The display plane matches the four vertices of the original centre LCD.
    const FTransform Screen(FRotator(22.95, -90, 0), FVector(36.5, -57.64, 88.8));
    Display->AttachToComponent(Car->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
    Display->SetRelativeLocationAndRotation(Showroom.InverseTransformPosition(Screen.GetLocation()),
        Showroom.InverseTransformRotation(Screen.GetRotation()));
    Display->SetRelativeScale3D(FVector(0.020));
    Display->SetDrawSize(FVector2D(500, 373));
    Display->SetBlendMode(EWidgetBlendMode::Opaque);
    Display->SetCollisionEnabled(ECollisionEnabled::NoCollision);
#if PLATFORM_ANDROID
    Display->SetManuallyRedraw(true);
    constexpr int32 UnitsFontSize = 41;
    constexpr int32 TripFontSize = 37;
#else
    constexpr int32 UnitsFontSize = 35;
    constexpr int32 TripFontSize = 31;
#endif
    static const auto SelectorHintFont = MakeShared<FCompositeFont>(NAME_None,
        FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf"),
        EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
    Display->SetSlateWidget(SNew(SBorder)
        .BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
        .BorderBackgroundColor(FLinearColor(0.008f, 0.013f, 0.020f))
        .Padding(FMargin(24, 9, 24, 22))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 18, 0)
                [
                    SNew(STextBlock)
                    .Font(FSlateFontInfo(SelectorHintFont, 40))
                    .ColorAndOpacity(FLinearColor(1.0f, 0.56f, 0.08f))
                    .Visibility_Lambda([this] { return bHazardLightsOn && bHazardBlinkPhase ? EVisibility::Visible : EVisibility::Hidden; })
                    .Text(INVTEXT("<"))
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 52))
                    .ColorAndOpacity(FLinearColor(0.71f, 0.80f, 0.88f))
                    .Text_Lambda([this] { return bPowered ? Drive->GetInstrumentGear() : FText::GetEmpty(); })
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(18, 0, 0, 0)
                [
                    SNew(STextBlock)
                    .Font(FSlateFontInfo(SelectorHintFont, 40))
                    .ColorAndOpacity(FLinearColor(1.0f, 0.56f, 0.08f))
                    .Visibility_Lambda([this] { return bHazardLightsOn && bHazardBlinkPhase ? EVisibility::Visible : EVisibility::Hidden; })
                    .Text(INVTEXT(">"))
                ]
            ]
            + SVerticalBox::Slot().FillHeight(1.0f).Padding(0, 0, 0, 7)
            [
                SNew(SScaleBox)
                .Stretch(EStretch::ScaleToFit)
                .StretchDirection(EStretchDirection::DownOnly)
                .HAlign(HAlign_Center)
                .VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 136))
                    .ColorAndOpacity(FLinearColor(0.91f, 0.95f, 1.0f))
                    .Text_Lambda([this] { return bPowered ? FText::AsNumber(Drive->GetSpeedKph()) : FText::GetEmpty(); })
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(STextBlock)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", UnitsFontSize))
                .ColorAndOpacity(FLinearColor(0.62f, 0.71f, 0.80f))
                .Text_Lambda([this] { return bPowered ? INVTEXT("km/h") : FText::GetEmpty(); })
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(STextBlock)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", TripFontSize))
                .Visibility_Lambda([this]
                {
                    return !bHazardLightsOn && !bOncomingWarning && Drive->GetAudiSelectorHint().IsEmpty() && !Drive->HasReachedRoadEnd()
                        ? EVisibility::Visible : EVisibility::Collapsed;
                })
                .ColorAndOpacity(FLinearColor(0.62f, 0.71f, 0.80f))
                .Text_Lambda([this]
                {
                    if (!bPowered)
                    {
                        return FText::GetEmpty();
                    }
                    FNumberFormattingOptions Format;
                    Format.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
                    return FText::Format(bLightsOn ? INVTEXT("LIGHTS   {0} km") : INVTEXT("TRIP   {0} km"),
                        FText::AsNumber(Drive->GetTripKm(), &Format));
                })
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(STextBlock).Font(FSlateFontInfo(SelectorHintFont, TripFontSize))
                .ColorAndOpacity_Lambda([this]() -> FSlateColor
                {
                    if (bHazardLightsOn || bOncomingWarning)
                    {
                        return FLinearColor(1.0f, 0.34f, 0.22f);
                    }
                    return FLinearColor(1.0f, 0.63f, 0.26f);
                })
                .Visibility_Lambda([this]
                {
                    return !bHazardLightsOn && !bOncomingWarning && Drive->GetAudiSelectorHint().IsEmpty() && !Drive->HasReachedRoadEnd()
                        ? EVisibility::Collapsed : EVisibility::Visible;
                })
                .Text_Lambda([this]
                {
                    if (bAirbagActive)
                    {
                        return NSLOCTEXT("CarVRCabin", "AirbagCrashBanner", "气囊已弹出 · 双闪已开");
                    }
                    if (bHazardLightsOn)
                    {
                        return NSLOCTEXT("CarVRCabin", "HazardCrashBanner", "碰撞保护 · 双闪已开");
                    }
                    if (bOncomingWarning)
                    {
                        return NSLOCTEXT("CarVRCabin", "OncomingBanner", "逆行预警 · 注意来车");
                    }
                    if (!Drive->GetAudiSelectorHint().IsEmpty())
                    {
                        return Drive->GetAudiSelectorHint();
                    }
                    return NSLOCTEXT("CarVRCabin", "RoadArrival", "已到终点 · 请驻车");
                })
            ]
        ]);

    AddControl(ECarCabinControl::DriverHandle, TEXT("L_frontdoor"), {71.5, -89, 86.2}, {-1, 0, 0}, 6.8);
    AddControl(ECarCabinControl::PassengerHandle, TEXT("R_frontdoor"), {-71.5, -89, 86.2}, {1, 0, 0}, 6.8);
    AddControl(ECarCabinControl::DriverWindow, TEXT("L_frontdoor"), {70.8, -96.2, 66.0}, {-0.20, 0, 1}, 1.85);
    AddControl(ECarCabinControl::PassengerWindow, TEXT("L_frontdoor"), {73.2, -96.1, 66.1}, {-0.20, 0, 1}, 1.5);
    AddControl(ECarCabinControl::PassengerWindow, TEXT("R_frontdoor"), {-71.9, -96.6, 66.0}, {0.20, 0, 1}, 2.5);
    AddControl(ECarCabinControl::Horn, TEXT("steeringwheel"), {36.49, -88.75, 86.83}, {0, -0.93, 0.37}, 4.1);
    AddControl(ECarCabinControl::Headlights, TEXT("SM_lightControls"), {60.6, -71.1, 79.0}, {0, -1, 0.1}, 2.6);

    AddDoor(false, TEXT("L_frontdoor"), TEXT("L_window_front"));
    AddDoor(true, TEXT("R_frontdoor"), TEXT("R_window_front"));
    AddGlass(TEXT("SM_doorGlassExtLeft"), false);
    AddGlass(TEXT("SM_doorGlassIntLeft"), false);
    AddGlass(TEXT("SM_doorGlassExtRight"), true);
    AddGlass(TEXT("SM_doorGlassIntRight"), true);
#if PLATFORM_ANDROID
    MobileHeadlightMaterial = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/M_PicoHeadlightEmitter.M_PicoHeadlightEmitter"));
#endif
    // The desktop showroom starts with the same Audi lamp elements illuminated.
    for (const FName Name : {FName(TEXT("SM_headlightBrowLight")), FName(TEXT("SM_headlightBulbB")),
        FName(TEXT("SM_Iheadlightglass")), FName(TEXT("SM_headlightHalBulb"))})
    {
        UMeshComponent* Mesh = Cast<UMeshComponent>(FindPart(Name));
        UMaterialInterface* Material = Mesh ? Mesh->GetMaterial(0) : nullptr;
        float Intensity = 0.0f;
        if (!Material || !Material->GetScalarParameterValue(FMaterialParameterInfo(HeadlightIntensityParameter), Intensity))
        {
            continue;
        }
        UMaterialInstanceDynamic* Emitter = Cast<UMaterialInstanceDynamic>(Material);
        if (!Emitter)
        {
            Emitter = Mesh->CreateDynamicMaterialInstance(0, Material);
        }
        if (Emitter)
        {
            HeadlightEmitters.AddUnique(Emitter);
            // Use the original bulb and LED geometry. Keep the inner and outer glass on their glass materials.
            if (MobileHeadlightMaterial && Name != TEXT("SM_Iheadlightglass"))
            {
                HeadlightSurfaces.Add({Mesh, Emitter});
            }
        }
    }
    SetHeadlights(true);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin assets original_lcd=%d needles=%d controls=%d window_meshes=%d"),
        OriginalDisplay.IsValid(), int32(Tachometer.Mesh.IsValid()) + int32(Speedometer.Mesh.IsValid()),
        Controls.Num(), Windows[0].Glass.Num() + Windows[1].Glass.Num());
}

#if !UE_BUILD_SHIPPING
void UCarVRCabin::CaptureInstrumentForValidation(int32 Sample)
{
    if (!Display || !Display->IsVisible())
    {
        return;
    }
    const float RedrawTime = Display->GetRedrawTime();
    const bool bTickOffscreen = Display->GetTickWhenOffscreen();
    Display->SetRedrawTime(0.0f);
    Display->SetTickWhenOffscreen(true);
    Display->RequestRedraw();
    Display->TickComponent(0.0f, LEVELTICK_All, &Display->PrimaryComponentTick);
    Display->SetRedrawTime(RedrawTime);
    Display->SetTickWhenOffscreen(bTickOffscreen);

    const FString Directory = FPaths::ProjectSavedDir() / TEXT("InstrumentValidation");
    IFileManager::Get().MakeDirectory(*Directory, true);
    const FString Gear = Drive->GetInstrumentGear().ToString();
    const int32 Speed = Drive->GetSpeedKph();
    const FString Filename = FString::Printf(TEXT("%02d-%s-%d.png"), Sample, *Gear, Speed);
    FBufferArchive Png;
    UTextureRenderTarget2D* RenderTarget = Display->GetRenderTarget();
    const bool bSaved = RenderTarget && FImageUtils::ExportRenderTarget2DAsPNG(RenderTarget, Png) &&
        !Png.IsEmpty() && FFileHelper::SaveArrayToFile(Png, *(Directory / Filename));
    UE_LOG(LogTemp, Display, TEXT("CarSpatial instrument sample=%d gear=%s kph=%d saved=%d file=%s"),
        Sample, *Gear, Speed, bSaved, *Filename);
}
#endif

void UCarVRCabin::AddControl(ECarCabinControl Id, FName Part, const FVector& Center, const FVector& Normal, double Radius)
{
    if (auto* Anchor = FindPart(Part))
    {
        const FTransform Base = Anchor->GetComponentTransform();
        Controls.Add({Id, Anchor, Base.InverseTransformPosition(Center),
            Base.InverseTransformVectorNoScale(Normal.GetSafeNormal()), Radius});
    }
}

void UCarVRCabin::AddDoor(bool bPassenger, FName HingeName, FName WindowName)
{
    USceneComponent* Hinge = FindPart(HingeName);
    if (!Hinge)
    {
        return;
    }
    // The original carriers are attached to animated skeleton bones. Keep their mesh hierarchy
    // but control the hinges directly so playback changes cannot twist or reopen a latched door.
    FDoor& Door = Doors[bPassenger];
    Door.Hinge = Hinge;
    Door.FactoryHinge = {Hinge, Hinge->GetAttachParent(), Hinge->GetAttachSocketName()};
    Hinge->AttachToComponent(Car->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
    Door.ClosedRotation = Hinge->GetRelativeRotation().Quaternion();
    Door.Axis = Car->GetRootComponent()->GetComponentTransform().InverseTransformVectorNoScale(
        FVector(0, 0, bPassenger ? -1 : 1));
    if (USceneComponent* Window = FindPart(WindowName))
    {
        Door.FactoryWindow = {Window, Window->GetAttachParent(), Window->GetAttachSocketName()};
        Window->AttachToComponent(Hinge, FAttachmentTransformRules::KeepWorldTransform);
    }
}

void UCarVRCabin::WithFactoryDoorAttachments(TFunctionRef<void()> Apply)
{
    const auto Attach = [](USceneComponent* Part, USceneComponent* Parent, FName Socket = NAME_None)
    {
        if (Part && Parent && (Part->GetAttachParent() != Parent || Part->GetAttachSocketName() != Socket))
        {
            Part->AttachToComponent(Parent, FAttachmentTransformRules::KeepWorldTransform, Socket);
        }
    };
    // The factory variant paths include the original socket hierarchy. Restore it for the
    // synchronous apply/readback, then keep the independent hinges and their current pose.
    for (const FDoor& Door : Doors)
    {
        Attach(Door.FactoryHinge.Part.Get(), Door.FactoryHinge.Parent.Get(), Door.FactoryHinge.Socket);
        Attach(Door.FactoryWindow.Part.Get(), Door.FactoryWindow.Parent.Get(), Door.FactoryWindow.Socket);
    }
    Apply();
    for (const FDoor& Door : Doors)
    {
        Attach(Door.Hinge.Get(), Car->GetRootComponent());
        Attach(Door.FactoryWindow.Part.Get(), Door.Hinge.Get());
    }
}

bool UCarVRCabin::SetDoor(bool bPassenger, bool bOpen)
{
    FDoor& Door = Doors[bPassenger];
    if (!Door.Hinge.IsValid() || Door.Target == (bOpen ? 1.0f : 0.0f))
    {
        return false;
    }
    Door.Target = bOpen ? 1.0f : 0.0f;
    const TCHAR* CuePath = bPassenger
        ? (bOpen
            ? TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Door_Pass_Ext_Open_01_Cue")
            : TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Door_Pass_Ext_Close_01_Cue"))
        : (bOpen
            ? TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Door_Driver_Ext_Open_01_Cue")
            : TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Door_Driver_Ext_Close_01_Cue"));
    if (USoundBase* Cue = LoadObject<USoundBase>(nullptr, CuePath))
    {
        UGameplayStatics::SpawnSoundAttached(Cue, Door.Hinge.Get());
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin door passenger=%d open=%d"), bPassenger, bOpen);
    return true;
}

void UCarVRCabin::AddGlass(FName Part, bool bPassenger)
{
    if (auto* Glass = Cast<UMeshComponent>(FindPart(Part)); Glass && Glass->GetAttachParent())
    {
        const FVector Direction(bPassenger ? -3.0 : 3.0, 0, -49.0);
        Windows[bPassenger].Glass.Add({Glass, Glass->GetRelativeLocation(),
            Glass->GetAttachParent()->GetComponentTransform().InverseTransformVectorNoScale(Direction)});
    }
}

void UCarVRCabin::SetInstrumentsVisible(bool bVisible, bool bEngineOn)
{
    const bool bChangedPower = bPowered != bEngineOn;
    const bool bChangedVisibility = bVisible != bInstrumentsVisible;
    if (!bChangedPower && !bChangedVisibility)
    {
        return;
    }
    bPowered = bEngineOn;
    bInstrumentsVisible = bVisible;
    GearPlate->SetVisibility(bVisible && bEngineOn);
    if (bVisible && bEngineOn)
    {
        GearPlate->RequestRedraw();
    }
#if PLATFORM_ANDROID
    const bool bShowLiveDisplay = bVisible && bEngineOn;
    const bool bShowPrintedInk = bVisible && !bEngineOn && PrintedDialInk;
    if (auto* Dial = FactoryDial.Get(); Dial && PrintedDialInk)
    {
        UMaterialInterface* Ink = bShowPrintedInk ? PrintedDialInk.Get() : OriginalDialInk.Get();
        Dial->SetMaterial(DialInkSlot, Ink);
    }
    if (bVisible)
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit power=%d printed=%d live_lcd=%d"),
            bEngineOn, bShowPrintedInk, bShowLiveDisplay);
    }
#else
    const bool bShowLiveDisplay = bVisible;
#endif
    Display->SetVisibility(bShowLiveDisplay);
    if (bShowLiveDisplay)
    {
        Display->RequestRedraw();
    }
    for (UWidgetComponent* Dial : DialFaces)
    {
        Dial->SetVisibility(bVisible);
        if (bVisible)
        {
            Dial->RequestRedraw();
        }
    }
    if (auto* Screen = OriginalDisplay.Get())
    {
        Screen->SetVisibility(!bShowLiveDisplay);
    }
    if (!bChangedVisibility)
    {
        return;
    }
    for (FNeedle* Needle : {&Tachometer, &Speedometer})
    {
        if (auto* Mesh = Needle->Mesh.Get())
        {
            Mesh->SetAbsolute(bVisible, bVisible, bVisible);
            if (!bVisible)
            {
                Mesh->SetRelativeTransform(Needle->OriginalRelative);
            }
        }
    }
}

void UCarVRCabin::SetDialDaylight(float Daylight)
{
    if (PrintedDialInk)
    {
        const float Light = FMath::Lerp(0.045f, 0.22f, FMath::Clamp(Daylight, 0.0f, 1.0f));
        PrintedDialInk->SetVectorParameterValue(TEXT("Printed Reflection"), FLinearColor(Light * 0.91f, Light, Light * 1.12f));
    }
}

void UCarVRCabin::ApplyNeedle(FNeedle& Needle, float Angle)
{
    if (auto* Mesh = Needle.Mesh.Get())
    {
        Needle.Angle = Angle;
        const FQuat Rotate(Needle.Axis, FMath::DegreesToRadians(Angle));
        FTransform Pose = Needle.VehicleRelative;
        FVector Position = Needle.Pivot + Rotate.RotateVector(Pose.GetLocation() - Needle.Pivot);
#if !PLATFORM_ANDROID
        // Raise the physical needle to clear the additional dial face.
        Position += Needle.Axis * 0.65;
#endif
        Pose.SetLocation(Position);
        Pose.SetRotation(Rotate * Pose.GetRotation());
        Mesh->SetWorldTransform(Pose * Car->GetActorTransform());
    }
}

void UCarVRCabin::Update(float DeltaTime, bool bEngineOn)
{
    bPowered = bEngineOn;
    if (bAirbagActive)
    {
        UpdateCrashEffects(DeltaTime);
    }
    if (bHazardLightsOn)
    {
        HazardTimer += DeltaTime;
        const bool bNewBlink = FMath::Fmod(HazardTimer, 0.72f) < 0.36f;
        if (bNewBlink != bHazardBlinkPhase)
        {
            bHazardBlinkPhase = bNewBlink;
            for (UMaterialInstanceDynamic* Emitter : HeadlightEmitters)
            {
                Emitter->SetScalarParameterValue(HeadlightIntensityParameter,
                    (bLightsOn || bHazardBlinkPhase) ? ShowroomHeadlightIntensity : 0.0f);
            }
            for (UStaticMeshComponent* Glow : HeadlightGlows)
            {
                Glow->SetVisibility(bLightsOn || bHazardBlinkPhase);
            }
            if (bInstrumentsVisible)
            {
                Display->RequestRedraw();
                if (USoundBase* Click = LoadObject<USoundBase>(nullptr,
                    TEXT("/Game/CarConfigurator/Shared/Audio/UI/UI_Click_13_Cue.UI_Click_13_Cue")))
                {
                    UGameplayStatics::SpawnSoundAttached(Click, Car->GetRootComponent(), NAME_None,
                        FVector(-75.0, 20.0, 82.0), EAttachLocation::KeepRelativeOffset, true,
                        bHazardBlinkPhase ? 0.28f : 0.20f, bHazardBlinkPhase ? 1.15f : 0.92f);
                }
            }
        }
    }
    if (bInstrumentsVisible)
    {
        const int32 SelectorGear = int32(Drive->GetGear()) + (Drive->GetDriveMode() == ECarDriveMode::Sport ? 8 : 0);
        if (GearPlateIndex != SelectorGear && bEngineOn)
        {
            GearPlateIndex = SelectorGear;
            GearPlate->RequestRedraw();
            UE_LOG(LogTemp, Display, TEXT("CarSpatial Audi selector backlight gear=%d visible=%d"), SelectorGear, GearPlate->IsVisible());
        }
#if PLATFORM_ANDROID
        const int32 Speed = Drive->GetSpeedKph();
        const int32 Gear = Drive->GetInstrumentGearIndex();
        const int32 TripTenths = FMath::RoundToInt(Drive->GetTripKm() * 10.0f);
        const FText& SelectorHint = Drive->GetAudiSelectorHint();
        if (Speed != DisplayedSpeed || Gear != DisplayedGear || TripTenths != DisplayedTripTenths ||
            !SelectorHint.IdenticalTo(DisplayedSelectorHint) || bDisplayedRoadArrival != Drive->HasReachedRoadEnd() ||
            bDisplayedHazardBlink != (bHazardLightsOn && bHazardBlinkPhase) || bDisplayedOncomingWarning != bOncomingWarning)
        {
            DisplayedSpeed = Speed;
            DisplayedGear = Gear;
            DisplayedTripTenths = TripTenths;
            DisplayedSelectorHint = SelectorHint;
            bDisplayedRoadArrival = Drive->HasReachedRoadEnd();
            bDisplayedHazardBlink = bHazardLightsOn && bHazardBlinkPhase;
            bDisplayedOncomingWarning = bOncomingWarning;
            Display->RequestRedraw();
        }
#endif
        ApplyNeedle(Speedometer, NeedleSweep * FMath::Clamp(Drive->GetSpeedExactKph() / 280.0f, 0.0f, 1.0f));
        ApplyNeedle(Tachometer, NeedleSweep * FMath::Clamp(Drive->GetEngineRPM() / 8000.0f, 0.0f, 1.0f));
    }
    for (FDoor& Door : Doors)
    {
        if (USceneComponent* Hinge = Door.Hinge.Get(); Hinge && Door.Position != Door.Target)
        {
            Door.Position = FMath::FInterpConstantTo(Door.Position, Door.Target, DeltaTime, 1.15f);
            const float Angle = 56.0f * FMath::SmoothStep(0.0f, 1.0f, Door.Position);
            Hinge->SetRelativeRotation(FQuat(Door.Axis, FMath::DegreesToRadians(Angle)) * Door.ClosedRotation);
        }
    }
    for (FWindow& Window : Windows)
    {
        if (Window.Position == Window.Target)
        {
            continue;
        }
        Window.Position = FMath::FInterpConstantTo(Window.Position, Window.Target, DeltaTime, 0.68f);
        for (const FGlass& Part : Window.Glass)
        {
            if (auto* Glass = Part.Mesh.Get())
            {
                Glass->SetRelativeLocation(Part.ClosedPosition + Part.Drop * Window.Position);
                Glass->SetVisibility(Window.Position < 0.97f);
            }
        }
    }
}

bool UCarVRCabin::SetWindow(bool bPassenger, bool bLower)
{
    FWindow& Window = Windows[bPassenger];
    const float Target = bLower ? 1.0f : 0.0f;
    if (Window.Glass.IsEmpty() || Window.Target == Target)
    {
        return false;
    }
    Window.Target = Target;
    const TCHAR* CuePath = bLower
        ? TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Window_Front_Open_01_Cue")
        : TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Window_Front_Close_01_Cue");
    if (USoundBase* Cue = LoadObject<USoundBase>(nullptr, CuePath))
    {
        UGameplayStatics::SpawnSoundAttached(Cue, Car->GetRootComponent(), NAME_None,
            FVector(130.0, bPassenger ? -70.0 : 70.0, 48.0), EAttachLocation::KeepRelativeOffset);
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin window passenger=%d lower=%d"), bPassenger, bLower);
    return true;
}

void UCarVRCabin::ToggleHeadlights()
{
    SetHeadlights(!bLightsOn);
}

void UCarVRCabin::SetHazardLights(bool bEnabled)
{
    if (bHazardLightsOn == bEnabled)
    {
        return;
    }
    bHazardLightsOn = bEnabled;
    HazardTimer = 0.0f;
    bHazardBlinkPhase = bEnabled;
    for (UMaterialInstanceDynamic* Emitter : HeadlightEmitters)
    {
        Emitter->SetScalarParameterValue(HeadlightIntensityParameter,
            (bLightsOn || bHazardBlinkPhase) ? ShowroomHeadlightIntensity : 0.0f);
    }
    for (UStaticMeshComponent* Glow : HeadlightGlows)
    {
        Glow->SetVisibility(bLightsOn || bHazardBlinkPhase);
    }
    if (Display)
    {
        Display->RequestRedraw();
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin hazards=%d"), bHazardLightsOn);
}

void UCarVRCabin::SetOncomingWarning(bool bWarn)
{
    if (bOncomingWarning == bWarn)
    {
        return;
    }
    bOncomingWarning = bWarn;
    if (Display)
    {
        Display->RequestRedraw();
    }
}

void UCarVRCabin::EnsureCrashEffectAssets()
{
    if (!Car || !Car->GetRootComponent())
    {
        return;
    }

    // 1. Sculpted automotive steering-wheel airbag pillow (UProceduralMeshComponent)
    if (!AirbagMesh)
    {
        AirbagMesh = NewObject<UProceduralMeshComponent>(Car, TEXT("AudiSteeringAirbag"));
        AirbagMesh->SetupAttachment(Car->GetRootComponent());
        AirbagMesh->SetMobility(EComponentMobility::Movable);
        AirbagMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        AirbagMesh->SetCastShadow(false);

        const FVector SteeringHub = Showroom.InverseTransformPosition(FVector(36.49, -85.92, 86.83));
        const FVector ColumnAxis = FVector(0.949, 0.0, 0.315).GetSafeNormal();
        AirbagBaseLocal = SteeringHub;
        AirbagBaseRot = FRotationMatrix::MakeFromXZ(ColumnAxis, FVector::UpVector).ToQuat();
        AirbagMesh->SetRelativeLocationAndRotation(AirbagBaseLocal, AirbagBaseRot);

        constexpr int32 Rings = 16;
        constexpr int32 Sectors = 24;
        TArray<FVector> Vertices;
        TArray<FVector> Normals;
        TArray<FVector2D> UVs;
        TArray<int32> Triangles;
        Vertices.Reserve((Rings + 1) * (Sectors + 1));
        Normals.Reserve((Rings + 1) * (Sectors + 1));
        UVs.Reserve((Rings + 1) * (Sectors + 1));
        for (int32 R = 0; R <= Rings; ++R)
        {
            const float V = static_cast<float>(R) / Rings;
            const float Phi = V * UE_PI;
            const float SinP = FMath::Sin(Phi);
            const float CosP = FMath::Cos(Phi);
            for (int32 S = 0; S <= Sectors; ++S)
            {
                const float U = static_cast<float>(S) / Sectors;
                const float Theta = U * UE_TWO_PI;
                const float CosT = FMath::Cos(Theta);
                const float SinT = FMath::Sin(Theta);

                // Cushion super-ellipsoid with realistic radial fabric creases and flattened face
                const float Wrinkle = 1.0f + 0.032f * FMath::Sin(Theta * 9.0f) * SinP * SinP
                    + 0.018f * FMath::Cos(Phi * 6.0f);
                const float DepthSign = CosP >= 0.0f ? 1.0f : -1.0f;
                const float DepthCurve = DepthSign * FMath::Pow(FMath::Abs(CosP), 0.72f);
                const float X = (DepthCurve * 11.2f + 5.5f) * Wrinkle;
                const float Y = SinP * CosT * 17.5f * Wrinkle;
                const float Z = SinP * SinT * 16.5f * Wrinkle;
                Vertices.Emplace(X, Y, Z);
                Normals.Emplace(FVector(DepthCurve / 11.2f, SinP * CosT / 17.5f, SinP * SinT / 16.5f).GetSafeNormal());
                UVs.Emplace(U, V);
            }
        }
        for (int32 R = 0; R < Rings; ++R)
        {
            for (int32 S = 0; S < Sectors; ++S)
            {
                const int32 A = R * (Sectors + 1) + S;
                const int32 B = A + Sectors + 1;
                Triangles.Add(A);
                Triangles.Add(B);
                Triangles.Add(A + 1);
                Triangles.Add(A + 1);
                Triangles.Add(B);
                Triangles.Add(B + 1);
            }
        }
        AirbagMesh->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, {}, {}, false);
        if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
        {
            auto* Fabric = UMaterialInstanceDynamic::Create(Base, AirbagMesh);
            Fabric->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.75f, 0.73f, 0.69f));
            AirbagMesh->SetMaterial(0, Fabric);
        }
        AirbagMesh->SetVisibility(false);
        AirbagMesh->RegisterComponent();
    }

    // 2. Brief deployment powder mist around the steering wheel hub
    if (!AirbagDustTexture)
    {
        constexpr int32 Size = 96;
        AirbagDustTexture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
        if (AirbagDustTexture)
        {
            AirbagDustTexture->SRGB = true;
            FTexture2DMipMap& Mip = AirbagDustTexture->GetPlatformData()->Mips[0];
            uint8* Pixels = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
            for (int32 Y = 0; Y < Size; ++Y)
            {
                for (int32 X = 0; X < Size; ++X)
                {
                    const float U = (X + 0.5f) / Size * 2.0f - 1.0f;
                    const float V = (Y + 0.5f) / Size * 2.0f - 1.0f;
                    const float R = FMath::Sqrt(U * U + V * V);
                    const float Soft = FMath::Clamp(1.0f - R, 0.0f, 1.0f);
                    const float Alpha = FMath::Pow(Soft, 2.0f) * 0.52f;
                    const int32 Idx = (Y * Size + X) * 4;
                    Pixels[Idx + 0] = 235;
                    Pixels[Idx + 1] = 236;
                    Pixels[Idx + 2] = 238;
                    Pixels[Idx + 3] = static_cast<uint8>(Alpha * 255.0f);
                }
            }
            Mip.BulkData.Unlock();
            AirbagDustTexture->UpdateResource();
        }
    }
    if (!AirbagDust && AirbagDustTexture)
    {
        AirbagDust = NewObject<UWidgetComponent>(Car, TEXT("AudiAirbagDust"));
        AirbagDust->SetupAttachment(Car->GetRootComponent());
        AirbagDust->SetWidgetSpace(EWidgetSpace::World);
        AirbagDust->SetDrawSize(FVector2D(96, 96));
        AirbagDust->SetBlendMode(EWidgetBlendMode::Transparent);
        AirbagDust->SetBackgroundColor(FLinearColor::Transparent);
        AirbagDust->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        AirbagDust->SetCastShadow(false);
        AirbagDust->SetWindowFocusable(false);
        AirbagDust->SetManuallyRedraw(true);
        const auto DustBrush = MakeShared<FSlateImageBrush>(AirbagDustTexture.Get(), FVector2D(96, 96));
        AirbagDust->SetSlateWidget(SNew(SImage).Image_Lambda([DustBrush]() -> const FSlateBrush* { return &DustBrush.Get(); }));
        AirbagDust->SetRelativeLocationAndRotation(AirbagBaseLocal + AirbagBaseRot.RotateVector(FVector(14.0, 0.0, 2.0)), AirbagBaseRot);
        AirbagDust->SetVisibility(false);
        AirbagDust->RegisterComponent();
        AirbagDust->RequestRedraw();
    }

    // 3. Procedural laminated auto-glass spiderweb windshield crack overlay
    if (!WindshieldCrackTexture)
    {
        constexpr int32 W = 512;
        constexpr int32 H = 256;
        WindshieldCrackTexture = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
        if (WindshieldCrackTexture)
        {
            WindshieldCrackTexture->SRGB = true;
            WindshieldCrackTexture->Filter = TF_Bilinear;
            FTexture2DMipMap& Mip = WindshieldCrackTexture->GetPlatformData()->Mips[0];
            uint8* Pixels = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
            FMemory::Memzero(Pixels, W * H * 4);

            auto Plot = [&](int32 X, int32 Y, float Alpha, uint8 R, uint8 G, uint8 B)
            {
                if (X < 0 || X >= W || Y < 0 || Y >= H) { return; }
                const int32 Idx = (Y * W + X) * 4;
                const uint8 A = static_cast<uint8>(FMath::Clamp(Alpha, 0.0f, 1.0f) * 255.0f);
                if (A > Pixels[Idx + 3])
                {
                    Pixels[Idx + 0] = B;
                    Pixels[Idx + 1] = G;
                    Pixels[Idx + 2] = R;
                    Pixels[Idx + 3] = A;
                }
            };
            auto DrawCrackSeg = [&](FVector2f A, FVector2f B, float Thickness, float Brightness)
            {
                const float Dist = FVector2f::Distance(A, B);
                const int32 Steps = FMath::Max(1, FMath::CeilToInt(Dist * 1.4f));
                for (int32 I = 0; I <= Steps; ++I)
                {
                    const FVector2f P = FMath::Lerp(A, B, static_cast<float>(I) / Steps);
                    const int32 Rad = FMath::CeilToInt(Thickness);
                    for (int32 Dy = -Rad; Dy <= Rad; ++Dy)
                    {
                        for (int32 Dx = -Rad; Dx <= Rad; ++Dx)
                        {
                            const float D = FMath::Sqrt(static_cast<float>(Dx * Dx + Dy * Dy));
                            if (D <= Thickness)
                            {
                                const float Falloff = 1.0f - D / FMath::Max(0.5f, Thickness);
                                Plot(FMath::RoundToInt(P.X) + Dx, FMath::RoundToInt(P.Y) + Dy,
                                    Falloff * Brightness, 232, 242, 250);
                            }
                        }
                    }
                }
            };
            auto BuildCrater = [&](FVector2f Center, float MaxRadius, int32 RayCount, int32 RingCount, int32 Seed)
            {
                FRandomStream Rand(Seed);
                // Crushed frosty core at impact point
                const int32 CoreR = FMath::RoundToInt(MaxRadius * 0.14f);
                for (int32 Dy = -CoreR; Dy <= CoreR; ++Dy)
                {
                    for (int32 Dx = -CoreR; Dx <= CoreR; ++Dx)
                    {
                        const float D = FMath::Sqrt(static_cast<float>(Dx * Dx + Dy * Dy)) / FMath::Max(1, CoreR);
                        if (D < 1.0f)
                        {
                            const float Speck = Rand.FRandRange(0.55f, 1.0f);
                            Plot(FMath::RoundToInt(Center.X) + Dx, FMath::RoundToInt(Center.Y) + Dy,
                                (1.0f - D * D) * 0.85f * Speck, 240, 246, 252);
                        }
                    }
                }
                TArray<float> RayAngles;
                RayAngles.Reserve(RayCount);
                for (int32 Ray = 0; Ray < RayCount; ++Ray)
                {
                    float Angle = (static_cast<float>(Ray) / RayCount) * UE_TWO_PI + Rand.FRandRange(-0.14f, 0.14f);
                    RayAngles.Add(Angle);
                    const float Len = MaxRadius * Rand.FRandRange(0.62f, 1.12f);
                    FVector2f Cur = Center;
                    constexpr int32 Segs = 7;
                    for (int32 Seg = 1; Seg <= Segs; ++Seg)
                    {
                        Angle += Rand.FRandRange(-0.16f, 0.16f);
                        const float StepLen = Len / Segs;
                        const FVector2f Next = Cur + FVector2f(FMath::Cos(Angle) * StepLen, FMath::Sin(Angle) * StepLen * 0.86f);
                        const float Fade = 1.0f - (static_cast<float>(Seg - 1) / Segs) * 0.52f;
                        DrawCrackSeg(Cur, Next, FMath::Lerp(2.1f, 0.9f, static_cast<float>(Seg) / Segs), 0.92f * Fade);
                        if (Seg >= 2 && Seg <= 5 && Rand.FRand() < 0.45f)
                        {
                            const float BranchAng = Angle + (Rand.FRand() < 0.5f ? 0.55f : -0.55f) + Rand.FRandRange(-0.2f, 0.2f);
                            const FVector2f BranchEnd = Next + FVector2f(FMath::Cos(BranchAng), FMath::Sin(BranchAng)) * (StepLen * Rand.FRandRange(0.9f, 1.7f));
                            DrawCrackSeg(Next, BranchEnd, 1.0f, 0.68f * Fade);
                        }
                        Cur = Next;
                    }
                }
                // Concentric spiderweb rings linking radial cracks
                for (int32 Ring = 1; Ring <= RingCount; ++Ring)
                {
                    const float R = MaxRadius * (0.14f + 0.13f * Ring);
                    const float RingAlpha = FMath::Lerp(0.82f, 0.44f, static_cast<float>(Ring) / RingCount);
                    for (int32 I = 0; I < RayAngles.Num(); ++I)
                    {
                        const float A0 = RayAngles[I];
                        const float A1 = RayAngles[(I + 1) % RayAngles.Num()];
                        const float R0 = R * Rand.FRandRange(0.86f, 1.14f);
                        const float R1 = R * Rand.FRandRange(0.86f, 1.14f);
                        const FVector2f P0 = Center + FVector2f(FMath::Cos(A0) * R0, FMath::Sin(A0) * R0 * 0.86f);
                        const FVector2f P1 = Center + FVector2f(FMath::Cos(A1) * R1, FMath::Sin(A1) * R1 * 0.86f);
                        if (Rand.FRand() < 0.88f)
                        {
                            DrawCrackSeg(P0, P1, 1.15f, RingAlpha);
                        }
                    }
                }
            };
            // Primary crater offset toward passenger/lower-right; secondary crack lower-left (keeps center driver view legible!)
            BuildCrater(FVector2f(W * 0.65f, H * 0.58f), 195.0f, 18, 5, 4129);
            BuildCrater(FVector2f(W * 0.21f, H * 0.68f), 115.0f, 10, 3, 7301);

            Mip.BulkData.Unlock();
            WindshieldCrackTexture->UpdateResource();
        }
    }
    if (!WindshieldCrack && WindshieldCrackTexture)
    {
        WindshieldCrack = NewObject<UWidgetComponent>(Car, TEXT("AudiWindshieldCrack"));
        WindshieldCrack->SetupAttachment(Car->GetRootComponent());
        WindshieldCrack->SetWidgetSpace(EWidgetSpace::World);
        WindshieldCrack->SetDrawSize(FVector2D(512, 256));
        WindshieldCrack->SetBlendMode(EWidgetBlendMode::Transparent);
        WindshieldCrack->SetBackgroundColor(FLinearColor::Transparent);
        WindshieldCrack->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        WindshieldCrack->SetCastShadow(false);
        WindshieldCrack->SetWindowFocusable(false);
        WindshieldCrack->SetManuallyRedraw(true);
        WindshieldCrack->SetTranslucentSortPriority(2);
        const auto CrackBrush = MakeShared<FSlateImageBrush>(WindshieldCrackTexture.Get(), FVector2D(512, 256));
        WindshieldCrack->SetSlateWidget(SNew(SImage).Image_Lambda([CrackBrush]() -> const FSlateBrush* { return &CrackBrush.Get(); }));
        const FVector WindshieldPos = Showroom.InverseTransformPosition(FVector(5.0, -47.0, 108.5));
        const FVector DriverEyeLocal = Showroom.InverseTransformPosition(FVector(5.0, -124.0, 111.0));
        const FRotator Facing = (DriverEyeLocal - WindshieldPos).Rotation();
        // Tilt slightly backward to match the Audi A5 windshield rake angle
        const FQuat RakeRot = Facing.Quaternion() * FQuat(FVector::RightVector, FMath::DegreesToRadians(-24.0f));
        WindshieldCrack->SetRelativeLocationAndRotation(WindshieldPos, RakeRot);
        WindshieldCrack->SetRelativeScale3D(FVector(0.225));
        WindshieldCrack->SetVisibility(false);
        WindshieldCrack->RegisterComponent();
        WindshieldCrack->RequestRedraw();
    }
}

void UCarVRCabin::TriggerSevereCrashEffects()
{
    EnsureCrashEffectAssets();
    bAirbagActive = true;
    bWindshieldCracked = true;
    AirbagTimer = 0.0f;
    if (AirbagMesh)
    {
        AirbagMesh->SetVisibility(true);
    }
    if (AirbagDust)
    {
        AirbagDust->SetVisibility(true);
    }
    if (WindshieldCrack)
    {
        WindshieldCrack->SetVisibility(true);
        WindshieldCrack->RequestRedraw();
    }
    UpdateCrashEffects(0.016f);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin severe crash effects deployed airbag=%d windshield=%d"),
        AirbagMesh != nullptr, WindshieldCrack != nullptr);
}

void UCarVRCabin::ClearCrashEffects()
{
    bAirbagActive = false;
    bWindshieldCracked = false;
    AirbagTimer = 0.0f;
    if (AirbagMesh)
    {
        AirbagMesh->SetVisibility(false);
    }
    if (AirbagDust)
    {
        AirbagDust->SetVisibility(false);
    }
    if (WindshieldCrack)
    {
        WindshieldCrack->SetVisibility(false);
    }
}

void UCarVRCabin::UpdateCrashEffects(float DeltaTime)
{
    AirbagTimer += FMath::Clamp(DeltaTime, 0.0f, 0.05f);
    if (AirbagMesh && AirbagMesh->IsVisible())
    {
        FVector Scale = FVector::OneVector;
        FVector LocalOffset = FVector::ZeroVector;
        float DroopPitchDeg = 0.0f;
        if (AirbagTimer < 0.07f)
        {
            // Explosive deployment (0 -> 0.07s)
            const float Alpha = FMath::InterpEaseOut(0.0f, 1.0f, AirbagTimer / 0.07f, 2.2f);
            Scale = FVector(FMath::Lerp(0.08f, 1.06f, Alpha), FMath::Lerp(0.10f, 1.08f, Alpha), FMath::Lerp(0.10f, 1.06f, Alpha));
            LocalOffset.X = FMath::Lerp(0.0f, 11.5f, Alpha);
        }
        else if (AirbagTimer < 0.16f)
        {
            // Brief elastic settle (0.07s -> 0.16s)
            const float Alpha = (AirbagTimer - 0.07f) / 0.09f;
            Scale = FVector(FMath::Lerp(1.06f, 1.0f, Alpha), FMath::Lerp(1.08f, 1.0f, Alpha), FMath::Lerp(1.06f, 1.0f, Alpha));
            LocalOffset.X = FMath::Lerp(11.5f, 10.5f, Alpha);
        }
        else if (AirbagTimer < 1.00f)
        {
            // Hold inflated ~1s (stays >= 22 cm away from driver eye)
            const float Wobble = FMath::Sin((AirbagTimer - 0.16f) * 14.0f) * FMath::Exp(-(AirbagTimer - 0.16f) * 4.5f) * 0.03f;
            Scale = FVector(1.0f + Wobble, 1.0f - Wobble * 0.5f, 1.0f - Wobble * 0.5f);
            LocalOffset.X = 10.5f;
        }
        else
        {
            // Authentic post-crash gradual deflation & gravity droop over lower steering rim (1.0s -> 2.35s)
            const float Alpha = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp((AirbagTimer - 1.00f) / 1.35f, 0.0f, 1.0f));
            Scale = FVector(FMath::Lerp(1.0f, 0.28f, Alpha), FMath::Lerp(1.0f, 0.86f, Alpha), FMath::Lerp(1.0f, 0.72f, Alpha));
            LocalOffset.X = FMath::Lerp(10.5f, 3.2f, Alpha);
            LocalOffset.Z = FMath::Lerp(0.0f, -12.8f, Alpha);
            DroopPitchDeg = FMath::Lerp(0.0f, 26.0f, Alpha);
        }
        const FQuat Rot = AirbagBaseRot * FQuat(FVector::RightVector, FMath::DegreesToRadians(DroopPitchDeg));
        AirbagMesh->SetRelativeLocationAndRotation(AirbagBaseLocal + AirbagBaseRot.RotateVector(LocalOffset), Rot);
        AirbagMesh->SetRelativeScale3D(Scale);
    }

    if (AirbagDust && AirbagDust->IsVisible())
    {
        if (AirbagTimer >= 0.90f)
        {
            AirbagDust->SetVisibility(false);
        }
        else
        {
            const float Alpha = AirbagTimer / 0.90f;
            const float Scale = FMath::Lerp(0.18f, 0.62f, FMath::Sqrt(Alpha));
            const float Opacity = (1.0f - Alpha) * (1.0f - Alpha) * 0.65f;
            AirbagDust->SetRelativeScale3D(FVector(Scale));
            AirbagDust->SetTintColorAndOpacity(FLinearColor(0.95f, 0.96f, 0.98f, Opacity));
        }
    }
}

void UCarVRCabin::ResetDriveSession()
{
    SetHazardLights(false);
    SetOncomingWarning(false);
    ClearCrashEffects();
    for (FDoor& Door : Doors)
    {
        Door.Position = Door.Target = 0.0f;
        if (USceneComponent* Hinge = Door.Hinge.Get())
        {
            Hinge->SetRelativeRotation(Door.ClosedRotation);
        }
    }
    for (FWindow& Window : Windows)
    {
        Window.Position = Window.Target = 0.0f;
        for (const FGlass& Part : Window.Glass)
        {
            if (UMeshComponent* Glass = Part.Mesh.Get())
            {
                Glass->SetRelativeLocation(Part.ClosedPosition);
                Glass->SetVisibility(true);
            }
        }
    }
    for (FHandContact& Hand : Hands)
    {
        Hand = {};
    }
    SetInstrumentsVisible(false, false);
    GearPlateIndex = INDEX_NONE;
    RoadLightState = 0;
    bLightsBeforeRoad = false;
    SetHeadlights(false);
}

void UCarVRCabin::UpdateRoadHeadlights(bool bRoad, bool bIgnition, bool bWeather, bool bTunnel)
{
    const uint8 State = bRoad ? 1 | (bIgnition ? 2 : 0) | (bWeather ? 4 : 0) | (bTunnel ? 8 : 0) : 0;
    if (State == RoadLightState)
    {
        return;
    }
    if (RoadLightState == 0)
    {
        bLightsBeforeRoad = bLightsOn;
    }
    RoadLightState = State;
    SetHeadlights(bRoad ? bIgnition && (bWeather || bTunnel) : bLightsBeforeRoad);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial road headlights road=%d ignition=%d weather=%d tunnel=%d on=%d"),
        bRoad, bIgnition, bWeather, bTunnel, bLightsOn);
}

void UCarVRCabin::SetHeadlights(bool bEnabled)
{
    if (bLightsOn == bEnabled)
    {
        return;
    }
    bLightsOn = bEnabled;
    Display->RequestRedraw();
    for (UMaterialInstanceDynamic* Emitter : HeadlightEmitters)
    {
        Emitter->SetScalarParameterValue(HeadlightIntensityParameter, bLightsOn ? ShowroomHeadlightIntensity : 0.0f);
    }
    for (const FHeadlightSurface& Surface : HeadlightSurfaces)
    {
        if (UMeshComponent* Mesh = Surface.Mesh.Get())
        {
            Mesh->SetMaterial(0, bLightsOn ? MobileHeadlightMaterial.Get() : Surface.OriginalMaterial.Get());
        }
    }
    if (bLightsOn && Headlights.IsEmpty())
    {
#if PLATFORM_ANDROID
        UStaticMesh* GlowPlane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
        UMaterialInterface* GlowMaterial = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/CarConfigurator/VRWeather/M_PicoHeadlightGlow.M_PicoHeadlightGlow"));
#endif
        for (double Side : {-63.0, 63.0})
        {
            auto* Light = NewObject<USpotLightComponent>(Car);
            Light->SetupAttachment(Car->GetRootComponent());
            Light->SetMobility(EComponentMobility::Movable);
            Light->SetRelativeLocation(Showroom.InverseTransformPosition(FVector(Side, 88, 64)));
            Light->SetRelativeRotation(Showroom.InverseTransformRotation(FRotator(-6, 90, 0).Quaternion()));
#if PLATFORM_ANDROID
            Light->SetAttenuationRadius(1500.0f);
            Light->SetInnerConeAngle(13.0f);
            Light->SetOuterConeAngle(25.0f);
            Light->SetIntensity(2300.0f);
#else
            Light->SetAttenuationRadius(2600.0f);
            Light->SetInnerConeAngle(16.0f);
            Light->SetOuterConeAngle(28.0f);
            Light->SetIntensity(9000.0f);
#endif
            Light->SetCastShadows(false);
            Light->RegisterComponent();
            Headlights.Add(Light);
#if PLATFORM_ANDROID
            if (GlowPlane && GlowMaterial)
            {
                auto* Glow = NewObject<UStaticMeshComponent>(Car);
                Glow->SetupAttachment(Car->GetRootComponent());
                Glow->SetMobility(EComponentMobility::Movable);
                Glow->SetStaticMesh(GlowPlane);
                Glow->SetMaterial(0, GlowMaterial);
                const FQuat Facing = FRotationMatrix::MakeFromZY(FVector(Side * 0.006, 1.0, 0.0), FVector::UpVector).ToQuat();
                Glow->SetRelativeLocationAndRotation(
                    Showroom.InverseTransformPosition(FVector(Side, 87.0, 65.5)),
                    Showroom.InverseTransformRotation(Facing));
                Glow->SetRelativeScale3D(FVector(0.37, 0.16, 1.0));
                Glow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Glow->SetCanEverAffectNavigation(false);
                Glow->SetCastShadow(false);
                Glow->SetCullDistance(1600.0f);
                Glow->RegisterComponent();
                HeadlightGlows.Add(Glow);
            }
#endif
        }
    }
    for (USpotLightComponent* Light : Headlights)
    {
        Light->SetVisibility(bLightsOn);
    }
    for (UStaticMeshComponent* Glow : HeadlightGlows)
    {
        Glow->SetVisibility(bLightsOn);
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin headlights=%d emitters=%d projectors=%d mobile_surfaces=%d glows=%d"),
        bLightsOn, HeadlightEmitters.Num(), Headlights.Num(), HeadlightSurfaces.Num(), HeadlightGlows.Num());
}

void UCarVRCabin::VisitControls(TFunctionRef<void(ECarCabinControl, const FVector&, double)> Visit) const
{
    for (const FControl& Control : Controls)
    {
        if (const USceneComponent* Anchor = Control.Anchor.Get())
        {
            Visit(Control.Id, Anchor->GetComponentTransform().TransformPosition(Control.Center), Control.Radius);
        }
    }
}

bool UCarVRCabin::UpdateControls(const FXRHandTrackingState& Left, const FXRHandTrackingState& Right,
    bool bEnabled, TFunctionRef<void(ECarCabinControl, bool)> Activate)
{
    bool bConsumed = false;
    const auto CarTransform = Car->GetActorTransform();
    const double Now = GetWorld()->GetTimeSeconds();
    const FXRHandTrackingState* Input[] = {&Left, &Right};
    for (int32 HandIndex = 0; HandIndex < UE_ARRAY_COUNT(Hands); ++HandIndex)
    {
        FHandContact& State = Hands[HandIndex];
        const auto& Hand = *Input[HandIndex];
        if (!bEnabled || !Hand.bValid || Hand.TrackingStatus != ETrackingStatus::Tracked ||
            Hand.HandKeyLocations.Num() != EHandKeypointCount)
        {
            State = {};
            continue;
        }
        const FVector Tip = Hand.HandKeyLocations[IndexTip];
        const bool bPinched = FVector::Dist(Tip, Hand.HandKeyLocations[ThumbTip]) < (State.bPinched ? 3.6 : 2.4);
        const bool bNewPinch = bPinched && !State.bPinched && State.PreviousVehicleTip.IsSet();
        const FVector Previous = State.PreviousVehicleTip.IsSet() ? CarTransform.TransformPosition(*State.PreviousVehicleTip) : Tip;
        const bool bContinuous = FVector::DistSquared(Tip, Previous) < FMath::Square(14.0);
        if (!bPinched || !bContinuous)
        {
            State.LiftControl = INDEX_NONE;
        }
        State.bPinched = bPinched;
        State.PreviousVehicleTip = CarTransform.InverseTransformPosition(Tip);
        int32 Hit = INDEX_NONE;
        double Closest = TNumericLimits<double>::Max();
        bool bLower = true;
        for (int32 Index = 0; Index < Controls.Num(); ++Index)
        {
            const FControl& Control = Controls[Index];
            const USceneComponent* Anchor = Control.Anchor.Get();
            if (!Anchor)
            {
                continue;
            }
            const FTransform Transform = Anchor->GetComponentTransform();
            const FVector Center = Transform.TransformPosition(Control.Center);
            const FVector Normal = Transform.TransformVectorNoScale(Control.Normal);
            const FVector Offset = Tip - Center;
            const double Depth = FVector::DotProduct(Offset, Normal);
            const double RadiusSq = FVector::VectorPlaneProject(Offset, Normal).SizeSquared();
            if (State.Latched == Index && (FMath::Abs(Depth) > 4.0 || RadiusSq > FMath::Square(Control.Radius + 2.0)))
            {
                State.Latched = INDEX_NONE;
            }
            if (State.Latched == Index || Now - Control.LastActivation < 0.32 || !bContinuous)
            {
                continue;
            }

            const bool bWindow = IsWindowSwitch(Control.Id);
            const bool bHandle = Control.Id == ECarCabinControl::DriverHandle || Control.Id == ECarCabinControl::PassengerHandle;
            const double Before = FVector::DotProduct(Previous - Center, Normal);
            const bool bNear = FMath::Abs(Depth) < 2.3 && RadiusSq <= FMath::Square(Control.Radius);
            if (bWindow && bNewPinch && bNear)
            {
                State.LiftControl = Index;
                bConsumed = true;
            }
            const bool bLift = bWindow && State.LiftControl == Index && Depth > 2.6
                && RadiusSq <= FMath::Square(Control.Radius + 1.3);
            const bool bCross = !bPinched && !bHandle && Before > 0.85 && Depth <= 0.85 && Depth > -2.5;
            bool bPress = false;
            if (bCross)
            {
                const FVector Contact = FMath::Lerp(Previous, Tip, (Before - 0.85) / (Before - Depth));
                bPress = FVector::VectorPlaneProject(Contact - Center, Normal).SizeSquared() <= FMath::Square(Control.Radius);
            }
            if ((bPress || bLift || (bHandle && bNewPinch && bNear)) && RadiusSq < Closest)
            {
                Hit = Index;
                Closest = RadiusSq;
                bLower = !bWindow || (!bLift && !IsWindowLowered(Control.Id == ECarCabinControl::PassengerWindow));
            }
        }
        if (Controls.IsValidIndex(Hit))
        {
            FControl& Control = Controls[Hit];
            Control.LastActivation = Now;
            State.Latched = Hit;
            State.LiftControl = INDEX_NONE;
            Activate(Control.Id, bLower);
            bConsumed = true;
        }
        bConsumed |= State.LiftControl != INDEX_NONE;
    }
    return bConsumed;
}

#if !UE_BUILD_SHIPPING
FVector2D UCarVRCabin::GetNeedleAngles() const
{
    const auto RelativeAngle = [this](const FNeedle& Needle)
    {
        const auto* Mesh = Needle.Mesh.Get();
        return Mesh ? FMath::RadiansToDegrees(Mesh->GetComponentTransform()
            .GetRelativeTransform(Car->GetActorTransform()).GetRotation().AngularDistance(Needle.VehicleRelative.GetRotation())) : -1.0;
    };
    return FVector2D(RelativeAngle(Speedometer), RelativeAngle(Tachometer));
}

void UCarVRCabin::CheckControls(TFunctionRef<void(ECarCabinControl, bool)> Activate)
{
    TMap<ECarCabinControl, int32> Count;
    const auto Capture = [&](ECarCabinControl Id, bool bLower)
    {
        ++Count.FindOrAdd(Id);
        Activate(Id, bLower);
    };
    const auto Gesture = [&](ECarCabinControl Id, bool bPinch, bool bLift)
    {
        FControl* Control = Controls.FindByPredicate([Id](const FControl& Item) { return Item.Id == Id; });
        if (!Control || !Control->Anchor.IsValid())
        {
            return;
        }
        const FTransform Transform = Control->Anchor->GetComponentTransform();
        const FVector Center = Transform.TransformPosition(Control->Center);
        const FVector Normal = Transform.TransformVectorNoScale(Control->Normal);
        const auto Feed = [&](double Depth, bool bPinched)
        {
            FXRHandTrackingState Hand;
            Hand.bValid = true;
            Hand.TrackingStatus = ETrackingStatus::Tracked;
            Hand.HandKeyLocations.Init(Center + Normal * Depth, EHandKeypointCount);
            Hand.HandKeyLocations[ThumbTip] += FVector(0, 0, bPinched ? 1.0 : 6.0);
            UpdateControls({}, Hand, true, Capture);
        };
        UpdateControls({}, {}, false, Capture);
        Feed(6.0, false);
        Feed(bPinch ? 1.1 : 0.4, bPinch);
        if (bLift)
        {
            Feed(4.0, true);
        }
        else
        {
            // Holding against the same switch must not generate a second command.
            Feed(bPinch ? 1.1 : 0.4, bPinch);
        }
    };
    const auto IsAtEnd = [&](bool bPassenger, bool bLower)
    {
        const FWindow& Window = Windows[bPassenger];
        if (Window.Glass.Num() != 2 || Window.Position != (bLower ? 1.0f : 0.0f))
        {
            return false;
        }
        for (const FGlass& Part : Window.Glass)
        {
            const UMeshComponent* Mesh = Part.Mesh.Get();
            if (!Mesh || !Mesh->GetRelativeLocation().Equals(Part.ClosedPosition + Part.Drop * Window.Position, 0.01)
                || Mesh->IsVisible() == bLower)
            {
                return false;
            }
        }
        return true;
    };
    Gesture(ECarCabinControl::DriverWindow, false, false);
    Gesture(ECarCabinControl::PassengerWindow, false, false);
    Update(2.0f, bPowered);
    const bool bBothLowered = IsAtEnd(false, true) && IsAtEnd(true, true);
    const bool bNoRepeat = Count.FindRef(ECarCabinControl::DriverWindow) == 1 && Count.FindRef(ECarCabinControl::PassengerWindow) == 1;
    for (FControl& Control : Controls)
    {
        if (IsWindowSwitch(Control.Id))
        {
            // Advance simulated time for the next independent interaction.
            Control.LastActivation -= 1.0;
        }
    }
    Gesture(ECarCabinControl::DriverWindow, false, false);
    Gesture(ECarCabinControl::PassengerWindow, false, false);
    Update(2.0f, bPowered);
    const bool bBothRaised = IsAtEnd(false, false) && IsAtEnd(true, false);
    const auto ReadyWindowPress = [&]
    {
        for (FControl& Control : Controls)
        {
            if (IsWindowSwitch(Control.Id))
            {
                Control.LastActivation -= 1.0;
            }
        }
    };
    ReadyWindowPress();
    Gesture(ECarCabinControl::DriverWindow, false, false);
    Update(0.3f, bPowered);
    ReadyWindowPress();
    Gesture(ECarCabinControl::DriverWindow, false, false);
    Update(2.0f, bPowered);
    const bool bReversedMidTravel = IsAtEnd(false, false) && Count.FindRef(ECarCabinControl::DriverWindow) == 4;
    ReadyWindowPress();
    Gesture(ECarCabinControl::PassengerWindow, false, false);
    ReadyWindowPress();
    Gesture(ECarCabinControl::PassengerWindow, true, true);
    Update(2.0f, bPowered);
    const bool bLiftStillRaises = IsAtEnd(true, false) && Count.FindRef(ECarCabinControl::PassengerWindow) == 4;
    Gesture(ECarCabinControl::Horn, false, false);
    const bool bOriginalHeadlights = bLightsOn;
    Gesture(ECarCabinControl::Headlights, false, false);
    const bool bLights = bLightsOn != bOriginalHeadlights && Headlights.Num() == 2 &&
        Headlights[0]->IsVisible() == bLightsOn && Headlights[1]->IsVisible() == bLightsOn;
    SetHeadlights(bOriginalHeadlights);
    Gesture(ECarCabinControl::DriverHandle, true, false);
    Gesture(ECarCabinControl::PassengerHandle, true, false);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit controls windows_down=%d windows_up=%d no_repeat=%d horn=%d headlights=%d driver_handle=%d passenger_handle=%d"),
        bBothLowered, bBothRaised, bNoRepeat, Count.FindRef(ECarCabinControl::Horn) == 1, bLights,
        Count.FindRef(ECarCabinControl::DriverHandle) == 1, Count.FindRef(ECarCabinControl::PassengerHandle) == 1);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial window press toggle=%d reverse_in_motion=%d lift=%d"),
        bBothLowered && bBothRaised, bReversedMidTravel, bLiftStillRaises);
    UpdateControls({}, {}, false, Capture);
}
#endif
