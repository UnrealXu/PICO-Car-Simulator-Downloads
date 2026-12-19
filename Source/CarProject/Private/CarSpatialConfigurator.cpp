#include "CarSpatialConfigurator.h"
#include "CarDriveMap.h"
#include "CarModelComparison.h"
#include "CarInfotainment.h"
#include "CarPicoWeather.h"
#include "CarShowroomVR.h"
#include "CarExplodedView.h"
#include "CarGuide.h"
#include "CarSpatialStyle.h"
#include "CarVRDrive.h"
#include "CarVRCabin.h"

#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StereoLayerComponent.h"
#include "Components/WidgetComponent.h"
#include "Components/WidgetInteractionComponent.h"
#include "Engine/Engine.h"
#include "Engine/LevelStreaming.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "StaticMeshResources.h"
#include "EngineUtils.h"
#include "MotionControllerComponent.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "UObject/StructOnScope.h"
#include "PropertyValue.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/WorldSettings.h"
#include "HeadMountedDisplayTypes.h"
#include "ImageUtils.h"
#include "IEyeTracker.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Layout/WidgetPath.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "LevelVariantSets.h"
#include "Variant.h"
#include "VariantObjectBinding.h"
#include "VariantSet.h"
#include "TimerManager.h"
#include "Styling/CoreStyle.h"
#include "Fonts/CompositeFont.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateImageBrush.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#if PLATFORM_ANDROID
#include <cstdio>
#include "Audio.h"
#include "Sound/SoundWaveProcedural.h"
#if !UE_BUILD_SHIPPING
#include "AudioMixerBlueprintLibrary.h"
#endif
#include "PICO_HMDFunctionLibrary.h"
#include "PICO_PassthroughFunctionLibrary.h"
#include "PICO_PassthroughLayer.h"
#endif

#define LOCTEXT_NAMESPACE "CarSpatialConfigurator"

namespace
{
#if PLATFORM_ANDROID
constexpr float MenuRasterScale = 2.0f;

void LoadSystemUICue(const char* Path, TArray<int16>& Samples, int32& SampleRate)
{
    // Read Android's system audio directory outside Unreal's project file layers.
    FILE* File = std::fopen(Path, "rb");
    if (!File)
    {
        return;
    }

    TArray<uint8> Bytes;
    constexpr int32 MaxCueSize = 256 * 1024;
    if (std::fseek(File, 0, SEEK_END) == 0)
    {
        const long Size = std::ftell(File);
        if (Size >= 44 && Size <= MaxCueSize && std::fseek(File, 0, SEEK_SET) == 0)
        {
            Bytes.SetNumUninitialized(static_cast<int32>(Size));
            if (std::fread(Bytes.GetData(), 1, Bytes.Num(), File) != static_cast<size_t>(Size))
            {
                Bytes.Reset();
            }
        }
    }
    std::fclose(File);

    FWaveModInfo Wave;
    if (Bytes.IsEmpty() || !Wave.ReadWaveInfo(Bytes.GetData(), Bytes.Num()) ||
        *Wave.pFormatTag != FWaveModInfo::WAVE_INFO_FORMAT_PCM ||
        (*Wave.pBitsPerSample != 16 && *Wave.pBitsPerSample != 24) ||
        (*Wave.pChannels != 1 && *Wave.pChannels != 2) ||
        *Wave.pSamplesPerSec < 8000 || *Wave.pSamplesPerSec > 96000)
    {
        return;
    }

    const int32 BytesPerSample = *Wave.pBitsPerSample / 8;
    const int32 BytesPerFrame = BytesPerSample * *Wave.pChannels;
    SampleRate = *Wave.pSamplesPerSec;
    Samples.SetNumUninitialized(Wave.SampleDataSize / BytesPerFrame);
    // Downmix to mono so the existing Unreal attenuation can place the cue at the control.
    const uint8* Frame = Wave.SampleDataStart;
    for (int16& Sample : Samples)
    {
        int32 Sum = 0;
        for (int32 Channel = 0; Channel < *Wave.pChannels; ++Channel)
        {
            const uint8* HighBytes = Frame + (Channel + 1) * BytesPerSample - 2;
            Sum += static_cast<int16>(HighBytes[0] | (HighBytes[1] << 8));
        }
        Sample = static_cast<int16>(Sum / *Wave.pChannels);
        Frame += BytesPerFrame;
    }
}
#else
constexpr float MenuRasterScale = 1.0f;
#endif
constexpr double GazeSoundDwell = 0.18;
constexpr double GazeSoundCooldown = 0.20;
constexpr double GazeSoundRearmDelay = 0.25;
constexpr int32 ViewPanelIndex = 5;

struct FCockpitHintMetadata : ISlateMetaData
{
    SLATE_METADATA_TYPE(FCockpitHintMetadata, ISlateMetaData)
    explicit FCockpitHintMetadata(FText InText, bool bInDrivingWeather = false)
        : Text(MoveTemp(InText)), bDrivingWeather(bInDrivingWeather) {}
    FText Text;
    bool bDrivingWeather;
};

TSharedPtr<SWidget> InteractiveWidgetUnder(const UWidgetInteractionComponent& Interaction)
{
    if (!Interaction.IsOverInteractableWidget())
    {
        return nullptr;
    }
    const auto& Widgets = Interaction.GetHoveredWidgetPath().Widgets;
    for (int32 Index = Widgets.Num() - 1; Index >= 0; --Index)
    {
        TSharedPtr<SWidget> Widget = Widgets[Index].Pin();
        if (Widget && Widget->IsEnabled() && Widget->IsInteractable())
        {
            return Widget;
        }
    }
    return nullptr;
}

void SetMenuWidget(UWidgetComponent* Panel, const TSharedRef<SWidget>& Content)
{
    Panel->SetSlateWidget(SNew(SDPIScaler).DPIScale(MenuRasterScale)[Content]);
}

const TCHAR* SaveSlot = TEXT("CarSpatialPresets");
TAutoConsoleVariable<bool> CVarWristMenuAutoOpen(
    TEXT("CarSpatial.WristMenu.AutoOpen"), false,
    TEXT("Show the quick menu when the left wrist is raised."));
TAutoConsoleVariable<bool> CVarAudiCockpitDirectTouch(
    TEXT("CarSpatial.AudiCockpit.DirectTouch"), false,
    TEXT("Use fingertip contact for the Audi cockpit UI; otherwise select with gaze and pinch."));
#if PLATFORM_ANDROID && !UE_BUILD_SHIPPING
TAutoConsoleVariable<int32> CVarLiveRearview(
    TEXT("r.CarProject.LiveRearview"),
    1,
    TEXT("Enable live mirrors on the next cabin entry."));
#endif
#if PLATFORM_ANDROID
constexpr float CabinFillIntensities[] = {6.8f, 4.5f};
const FName ExteriorOcclusionTag(TEXT("CarShowroomExteriorOcclusion"));
const TSet<FName> InteriorOnlyShadowCasters = {
    TEXT("SM_Trunkint"), TEXT("SM_Floormats"), TEXT("SM_Pedals"), TEXT("SM_Steeringwheel"),
    TEXT("SM_Centerconsolecontrol"), TEXT("SM_Heatingcontrol"), TEXT("SM_Rearcentervent"),
    TEXT("SM_Speakergrillleft"), TEXT("SM_Speakergrillright"), TEXT("SM_Seatbelts"),
    TEXT("SM_Dashcenter"), TEXT("SM_Dashmain"), TEXT("SM_Centerconsoleside"),
    TEXT("SM_Seatfrontleftbacka"), TEXT("SM_Seatfrontleftbota"), TEXT("SM_Seatfrontleftheada"),
    TEXT("SM_Seatfrontrightbacka"), TEXT("SM_Seatfrontrightbota"), TEXT("SM_Seatfrontrightheada"),
    TEXT("SM_Seatrearcenter"), TEXT("SM_Seatrearleftbacka"), TEXT("SM_Seatrearleftbota"),
    TEXT("SM_Seatrearrightbacka"), TEXT("SM_Seatrearrightbota"),
};
const TSet<FName> EnclosedTrunkParts = {
    TEXT("SM_Trunkint"), TEXT("SM_Trunkhingea"), TEXT("SM_Trunkhingebbumper"),
    TEXT("SM_Trunkliftlefta"), TEXT("SM_Trunkliftleftb"), TEXT("SM_Trunkliftrighta"), TEXT("SM_Trunkliftrightb"),
};
#endif
const FLinearColor& TextColor = CarSpatialStyle::GalleryInk;
const FLinearColor& Muted = CarSpatialStyle::GalleryMuted;
constexpr ECarDriveMap DriveMaps[] = {
    ECarDriveMap::Showroom, ECarDriveMap::SaltLake, ECarDriveMap::Mountain, ECarDriveMap::Coast
};
const FName DriveMapPhotos[] = {TEXT("Showroom"), TEXT("SaltLake"), TEXT("Mountain"), TEXT("Coast")};
const FName OptionIcons[] = {TEXT("GlyphPaint"), TEXT("GlyphWheel"), TEXT("GlyphTrim"), TEXT("GlyphLeather"), TEXT("GlyphSeat")};

class SDriveMapPreview : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SDriveMapPreview) {}
        SLATE_ARGUMENT(ECarDriveMap, Map)
        SLATE_ARGUMENT(TConstArrayView<FVector>, Overview)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Map = Args._Map;
        for (const FVector& World : Args._Overview)
        {
            const FVector2D P(-World.X, -World.Y);
            Path.Add(P);
            Bounds += P;
        }
    }

    FVector2D ComputeDesiredSize(float) const override { return FVector2D(510, 94); }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
        int32 Layer, const FWidgetStyle&, bool) const override
    {
        static const FSlateRoundedBoxBrush Background(FLinearColor::White, 14);
        const FVector2D Size = Geometry.GetLocalSize();
        const FLinearColor Colors[] = {{.040f,.064f,.082f}, {.074f,.067f,.044f}, {.043f,.080f,.065f}, {.039f,.074f,.094f}};
        FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(), &Background, ESlateDrawEffect::None,
            Colors[static_cast<int32>(Map)]);
        if (Path.Num() < 2)
        {
            return Layer;
        }
        const FVector2D Extent = Bounds.GetSize();
        const double Scale = FMath::Min((Size.X - 54) / FMath::Max(Extent.X, 1.0), (Size.Y - 46) / FMath::Max(Extent.Y, 1.0));
        TArray<FVector2D> Projected;
        for (const FVector2D& P : Path)
        {
            Projected.Add(Size * .5 + (P - Bounds.GetCenter()) * Scale);
        }
        const FVector2D Ends[] = {Projected[0], Projected.Last()};
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), Projected,
            ESlateDrawEffect::None, FLinearColor(.12f,.31f,.31f), true, 8);
        FSlateDrawElement::MakeLines(Elements, Layer + 2, Geometry.ToPaintGeometry(), MoveTemp(Projected),
            ESlateDrawEffect::None, CarSpatialStyle::GalleryAccent, true, 3);
        for (const FVector2D& End : Ends)
        {
            FSlateDrawElement::MakeBox(Elements, Layer + 3,
                Geometry.ToPaintGeometry(FVector2f(12, 12), FSlateLayoutTransform(FVector2f(End - FVector2D(6, 6)))),
                &Background, ESlateDrawEffect::None, FLinearColor(.91f,.96f,1.0f));
        }
        return Layer + 3;
    }

private:
    ECarDriveMap Map = ECarDriveMap::Showroom;
    FBox2D Bounds{ForceInit};
    TArray<FVector2D> Path;
};

class SWindowMoveDot : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SWindowMoveDot) {}
        SLATE_ATTRIBUTE(bool, Grabbed)
        SLATE_EVENT(FSimpleDelegate, OnHoverChanged)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Grabbed = Args._Grabbed;
        OnHoverChanged = Args._OnHoverChanged;
        SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
        SetRenderTransform(FSlateRenderTransform(FScale2D(1.0f, 1.0f)));
        static const FSlateRoundedBoxBrush IdleBar(
            FLinearColor(FColor(226, 234, 246, 118)), 5.5f,
            FLinearColor(FColor(255, 255, 255, 86)), 1.0f);
        static const FSlateRoundedBoxBrush FocusedBar(
            FLinearColor(FColor(250, 252, 255, 236)), 5.5f,
            FLinearColor(FColor(255, 255, 255, 255)), 1.35f);
        static const FSlateRoundedBoxBrush HeldBar(
            FLinearColor(FColor(248, 222, 178, 248)), 5.5f,
            FLinearColor(FColor(255, 242, 214, 255)), 1.5f);

        ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(104.0f).HeightOverride(10.0f)
            [
                SNew(SOverlay)
                + SOverlay::Slot()
                [
                    SNew(SBorder).Padding(0).BorderImage(&IdleBar).Visibility(EVisibility::HitTestInvisible)
                ]
                + SOverlay::Slot()
                [
                    SNew(SBorder).Padding(0).BorderImage(&FocusedBar)
                    .Visibility_Lambda([this] { return FocusAlpha > 0.02f ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                    .BorderBackgroundColor(this, &SWindowMoveDot::GetFocusColor)
                ]
                + SOverlay::Slot()
                [
                    SNew(SBorder).Padding(0).BorderImage(&HeldBar)
                    .Visibility_Lambda([this] { return GrabAlpha > 0.02f ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                    .BorderBackgroundColor(this, &SWindowMoveDot::GetGrabColor)
                ]
            ]
        ];
    }

    void OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override
    {
        SCompoundWidget::OnMouseEnter(Geometry, Event);
        bPointerInside = true;
        StartAnimation();
        OnHoverChanged.ExecuteIfBound();
    }

    void OnMouseLeave(const FPointerEvent& Event) override
    {
        SCompoundWidget::OnMouseLeave(Event);
        bPointerInside = false;
        StartAnimation();
        OnHoverChanged.ExecuteIfBound();
    }

    void NotifyGrabChanged()
    {
        StartAnimation();
        OnHoverChanged.ExecuteIfBound();
    }

    void SetExternalHover(bool bInHovered)
    {
        if (bExternalHovered != bInHovered)
        {
            bExternalHovered = bInHovered;
            if (!bInHovered)
            {
                bPointerInside = false;
            }
            StartAnimation();
            OnHoverChanged.ExecuteIfBound();
        }
    }

    bool StepSpring(float DeltaTime, bool bTargetActive, bool bTargetGrabbed)
    {
        const float Dt = FMath::Clamp(DeltaTime, 0.001f, 0.033f);
        const float TargetScale = bTargetGrabbed ? 1.26f : (bTargetActive ? 1.20f : 1.0f);
        constexpr float Stiffness = 340.0f;
        constexpr float Damping = 21.0f;
        const float Force = (TargetScale - SpringScale) * Stiffness - SpringVelocity * Damping;
        SpringVelocity += Force * Dt;
        SpringScale = FMath::Clamp(SpringScale + SpringVelocity * Dt, 0.90f, 1.36f);

        const float TargetFocus = (bTargetActive || bTargetGrabbed) ? 1.0f : 0.0f;
        const float TargetGrab = bTargetGrabbed ? 1.0f : 0.0f;
        FocusAlpha = FMath::FInterpTo(FocusAlpha, TargetFocus, Dt, bTargetActive ? 18.0f : 13.0f);
        GrabAlpha = FMath::FInterpTo(GrabAlpha, TargetGrab, Dt, 22.0f);

        const float ScaleY = FMath::Lerp(1.0f, 1.24f, FMath::Clamp((SpringScale - 1.0f) / 0.22f, -0.25f, 1.25f));
        SetRenderTransform(FSlateRenderTransform(FScale2D(SpringScale, ScaleY)));

        const bool bSettled = FMath::Abs(TargetScale - SpringScale) < 0.002f &&
            FMath::Abs(SpringVelocity) < 0.015f &&
            FMath::IsNearlyEqual(FocusAlpha, TargetFocus, 0.005f) &&
            FMath::IsNearlyEqual(GrabAlpha, TargetGrab, 0.005f);
        if (bSettled)
        {
            SpringScale = TargetScale;
            SpringVelocity = 0.0f;
            FocusAlpha = TargetFocus;
            GrabAlpha = TargetGrab;
            const float FinalScaleY = bTargetGrabbed ? 1.26f : (bTargetActive ? 1.22f : 1.0f);
            SetRenderTransform(FSlateRenderTransform(FScale2D(SpringScale, FinalScaleY)));
        }
        return !bSettled;
    }

    float GetSpringScale() const { return SpringScale; }
    float GetFocusAlpha() const { return FocusAlpha; }

private:
    void StartAnimation()
    {
        if (!ActiveTimer.IsValid())
        {
            ActiveTimer = RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SWindowMoveDot::Animate));
        }
    }

    EActiveTimerReturnType Animate(double, float DeltaTime)
    {
        const bool bIsGrabbed = Grabbed.Get(false);
        const bool bActive = bExternalHovered || bPointerInside || bIsGrabbed;
        const bool bContinue = StepSpring(DeltaTime, bActive, bIsGrabbed);
        // Always request a redraw including on the exact final settled frame so bManuallyRedraw never freezes mid-shrink.
        OnHoverChanged.ExecuteIfBound();
        if (!bContinue)
        {
            ActiveTimer.Reset();
            return EActiveTimerReturnType::Stop;
        }
        return EActiveTimerReturnType::Continue;
    }

    FSlateColor GetFocusColor() const { return FLinearColor(1.0f, 1.0f, 1.0f, FocusAlpha); }
    FSlateColor GetGrabColor() const { return FLinearColor(1.0f, 1.0f, 1.0f, GrabAlpha); }

    float SpringScale = 1.0f;
    float SpringVelocity = 0.0f;
    float FocusAlpha = 0.0f;
    float GrabAlpha = 0.0f;
    bool bPointerInside = false;
    bool bExternalHovered = false;
    TWeakPtr<FActiveTimerHandle> ActiveTimer;
    TAttribute<bool> Grabbed;
    FSimpleDelegate OnHoverChanged;
};

class SSpatialGlassButton : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SSpatialGlassButton)
        : _ButtonStyle(&CarSpatialStyle::GalleryButton())
        , _ContentPadding(FMargin(8, 8))
        , _HAlign(HAlign_Center)
        , _VAlign(VAlign_Center)
        , _CornerRadius(18.0f)
        , _HoverScale(1.036f)
        , _bLightActive(false)
    {}
        SLATE_STYLE_ARGUMENT(FButtonStyle, ButtonStyle)
        SLATE_ARGUMENT(FMargin, ContentPadding)
        SLATE_ARGUMENT(EHorizontalAlignment, HAlign)
        SLATE_ARGUMENT(EVerticalAlignment, VAlign)
        SLATE_ARGUMENT(float, CornerRadius)
        SLATE_ARGUMENT(float, HoverScale)
        SLATE_ARGUMENT(bool, bLightActive)
        SLATE_ARGUMENT(FText, ToolTip)
        SLATE_ARGUMENT(TSharedPtr<ISlateMetaData>, MetaData)
        SLATE_EVENT(FOnClicked, OnClicked)
        SLATE_EVENT(FSimpleDelegate, OnHovered)
        SLATE_EVENT(FSimpleDelegate, OnUnhovered)
        SLATE_DEFAULT_SLOT(FArguments, Content)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        MaxHoverScale = Args._HoverScale;
        bLightActive = Args._bLightActive;
        GlowBrush = MakeShared<FSlateRoundedBoxBrush>(
            FLinearColor(FColor(255, 255, 255, bLightActive ? 28 : 22)),
            Args._CornerRadius,
            FLinearColor(FColor(255, 255, 255, bLightActive ? 180 : 132)),
            1.25f);
        UserOnHovered = Args._OnHovered;
        UserOnUnhovered = Args._OnUnhovered;
        SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
        SetRenderTransform(FSlateRenderTransform(FScale2D(1.0f)));

        TSharedRef<SButton> InnerButton = SNew(SButton)
            .ButtonStyle(Args._ButtonStyle)
            .IsFocusable(false)
            .Clipping(EWidgetClipping::ClipToBounds)
            .ContentPadding(Args._ContentPadding)
            .HAlign(Args._HAlign)
            .VAlign(Args._VAlign)
            .OnClicked(Args._OnClicked)
            .OnHovered(this, &SSpatialGlassButton::HandleHovered)
            .OnUnhovered(this, &SSpatialGlassButton::HandleUnhovered)
            .OnPressed(this, &SSpatialGlassButton::HandlePressed)
            .OnReleased(this, &SSpatialGlassButton::HandleReleased)
            [Args._Content.Widget];
        if (!Args._ToolTip.IsEmpty())
        {
            InnerButton->SetToolTipText(Args._ToolTip);
        }
        if (Args._MetaData.IsValid())
        {
            InnerButton->AddMetadata(Args._MetaData.ToSharedRef());
        }

        ChildSlot.Padding(FMargin(1.5f))
        [
            SNew(SOverlay)
            + SOverlay::Slot()[InnerButton]
            + SOverlay::Slot()
            [
                SNew(SBorder)
                .Visibility_Lambda([this] { return HoverAlpha > 0.01f ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                .BorderImage(GlowBrush.Get())
                .ColorAndOpacity(this, &SSpatialGlassButton::GetGlowLinearColor)
            ]
        ];
    }

    float GetCurrentScale() const { return CurrentScale; }

private:
    void HandleHovered()
    {
        bHovered = true;
        Wake();
        UserOnHovered.ExecuteIfBound();
    }

    void HandleUnhovered()
    {
        bHovered = false;
        bPressed = false;
        Wake();
        UserOnUnhovered.ExecuteIfBound();
    }

    void HandlePressed()
    {
        bPressed = true;
        Wake();
    }

    void HandleReleased()
    {
        bPressed = false;
        Wake();
    }

    void Wake()
    {
        if (!Timer.IsValid())
        {
            Timer = RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SSpatialGlassButton::Step));
        }
    }

    EActiveTimerReturnType Step(double, float DeltaTime)
    {
        const float Dt = FMath::Clamp(DeltaTime, 0.001f, 0.033f);
        const float TargetHover = bHovered ? 1.0f : 0.0f;
        const float TargetScale = bPressed ? 0.956f : (bHovered ? MaxHoverScale : 1.0f);

        // Authentic Apple visionOS elastic spring (subtle bounce on lift, tactile recoil on pinch, crisp elastic return)
        constexpr float Stiffness = 380.0f;
        constexpr float Damping = 24.0f;
        const float Force = (TargetScale - CurrentScale) * Stiffness - ScaleVelocity * Damping;
        ScaleVelocity += Force * Dt;
        CurrentScale = FMath::Clamp(CurrentScale + ScaleVelocity * Dt, 0.92f, MaxHoverScale + 0.025f);
        HoverAlpha = FMath::FInterpTo(HoverAlpha, TargetHover, Dt, bHovered ? 18.0f : 14.0f);
        SetRenderTransform(FSlateRenderTransform(FScale2D(CurrentScale)));

        if (FMath::Abs(TargetScale - CurrentScale) < 0.0015f &&
            FMath::Abs(ScaleVelocity) < 0.012f &&
            FMath::IsNearlyEqual(HoverAlpha, TargetHover, 0.004f))
        {
            CurrentScale = TargetScale;
            ScaleVelocity = 0.0f;
            HoverAlpha = TargetHover;
            SetRenderTransform(FSlateRenderTransform(FScale2D(CurrentScale)));
            Timer.Reset();
            return EActiveTimerReturnType::Stop;
        }
        return EActiveTimerReturnType::Continue;
    }

    FLinearColor GetGlowLinearColor() const
    {
        return FLinearColor(1.0f, 1.0f, 1.0f, HoverAlpha * (bLightActive ? 0.55f : 0.88f));
    }

    TSharedPtr<FSlateRoundedBoxBrush> GlowBrush;
    TWeakPtr<FActiveTimerHandle> Timer;
    FSimpleDelegate UserOnHovered;
    FSimpleDelegate UserOnUnhovered;
    float MaxHoverScale = 1.036f;
    float CurrentScale = 1.0f;
    float ScaleVelocity = 0.0f;
    float HoverAlpha = 0.0f;
    bool bHovered = false;
    bool bPressed = false;
    bool bLightActive = false;
};

struct FShowroomView
{
    const TCHAR* Id;
    FText Label;
    FVector Position;
    bool bCabin = false;
};

const FShowroomView Views[] = {
    {TEXT("exterior"), LOCTEXT("ExteriorView", "车外"), {491, 574, 105}},
    {TEXT("side"), LOCTEXT("SideView", "侧面"), {565, -117, 117}},
    {TEXT("front"), LOCTEXT("FrontView", "正面"), {0, 410, 117}},
    {TEXT("wheel"), LOCTEXT("WheelView", "轮毂"), {238, 53, 72}},
    {TEXT("rear"), LOCTEXT("RearView", "车尾"), {0, -620, 117}},
    {TEXT("driver"), LOCTEXT("DriverView", "驾驶位"), {37, -124, 111}, true},
    {TEXT("passenger"), LOCTEXT("PassengerView", "副驾位"), {-38, -124, 111}, true},
    {TEXT("interior"), LOCTEXT("InteriorView", "座舱"), {0, -138, 110}, true}
};

struct FVehicleAction
{
    const TCHAR* Id;
    const TCHAR* BlueprintItem;
    FText Label;
    FVector Hotspot;
    bool bMomentary = false;
};

const FVehicleAction VehicleActions[] = {
    {TEXT("driver"), TEXT("NewEnumerator0"), LOCTEXT("DriverDoor", "驾驶门"), {92, -104, 64}},
    {TEXT("passenger"), TEXT("NewEnumerator1"), LOCTEXT("PassengerDoor", "副驾门"), {-88, -108, 65}},
    {TEXT("ignition"), TEXT("NewEnumerator2"), LOCTEXT("Ignition", "点火"), {10.903604, -66.010376, 62.68}},
    {TEXT("horn"), TEXT("NewEnumerator7"), LOCTEXT("Horn", "喇叭"), {36, -89, 86}, true},
    {TEXT("window"), TEXT("NewEnumerator3"), LOCTEXT("DriverWindow", "驾驶窗"), {0, 0, 0}},
    {TEXT("roof"), TEXT("NewEnumerator4"), LOCTEXT("Roof", "敞篷顶"), {0, -226, 122}},
    {TEXT("seat"), TEXT("NewEnumerator5"), LOCTEXT("SeatMove", "座椅"), {0, 0, 0}},
    {TEXT("trunk"), TEXT("NewEnumerator8"), LOCTEXT("Trunk", "后备厢"), {0, -345, 83}}
};

constexpr int32 IgnitionActionIndex = 2;
constexpr int32 HornActionIndex = 3;
constexpr int32 WindowActionIndex = 4;
constexpr int32 RoofActionIndex = 5;
constexpr int32 SeatActionIndex = 6;
constexpr int32 TrunkActionIndex = 7;
constexpr int32 WheelViewIndex = 3;
constexpr int32 DriverViewIndex = 5;
constexpr int32 WheelOptionGroup = 1;
constexpr double DoorReversalDelay = 3.2;

enum EWristPage : int32 { WristHome, WristVehicle, WristViews, WristConfig, WristVariants, WristPresets, WristSystem, WristWeather };

enum class ECarFontWeight : uint8 { Regular, Medium, Bold };

FSlateFontInfo ShowroomFont(int32 Size, ECarFontWeight Weight = ECarFontWeight::Regular)
{
    static const auto LoadWeight = [](const TCHAR* FileName) -> TSharedRef<FCompositeFont>
    {
        const FString FontPath = FPaths::ProjectContentDir() / TEXT("CarConfigurator/SpatialGallery/Fonts") / FileName;
        if (IFileManager::Get().FileExists(*FontPath))
        {
            return MakeShared<FCompositeFont>(NAME_None, FontPath, EFontHinting::AutoLight, EFontLoadingPolicy::LazyLoad);
        }
        return MakeShared<FCompositeFont>(
            NAME_None, FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf"),
            EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
    };
    static const TSharedRef<FCompositeFont> RegularFont = LoadWeight(TEXT("NotoSansSC-Regular.otf"));
    static const TSharedRef<FCompositeFont> MediumFont = LoadWeight(TEXT("NotoSansSC-Medium.otf"));
    static const TSharedRef<FCompositeFont> BoldFont = LoadWeight(TEXT("NotoSansSC-Bold.otf"));
    const TSharedRef<FCompositeFont>& Chosen = Weight == ECarFontWeight::Bold ? BoldFont
        : (Weight == ECarFontWeight::Medium ? MediumFont : RegularFont);
    FSlateFontInfo Info(Chosen, Size);
    Info.LetterSpacing = Weight == ECarFontWeight::Bold ? 18 : 10;
    return Info;
}

FText GroupName(int32 Index)
{
    const FText Groups[] = {LOCTEXT("PaintChinese", "车漆"), LOCTEXT("WheelsChinese", "轮毂"),
        LOCTEXT("TrimChinese", "饰条"), LOCTEXT("LeatherChinese", "皮革"), LOCTEXT("SeatChinese", "座椅")};
    return Index >= 0 && Index < UE_ARRAY_COUNT(Groups) ? Groups[Index] : LOCTEXT("OtherGroup", "其他配置");
}

FText VariantName(const UVariant* Variant, int32 Index)
{
    static const TMap<FString, FText> Names = {
        {TEXT("Tango Red Metallic"), LOCTEXT("TangoRed", "探戈红金属漆")},
        {TEXT("Myth Black Metallic"), LOCTEXT("MythBlack", "神话黑金属漆")},
        {TEXT("Ibis White"), LOCTEXT("IbisWhite", "朱鹭白")},
        {TEXT("Florett Silver Metallic"), LOCTEXT("FlorettSilver", "花剑银金属漆")},
        {TEXT("Navarra Blue Metallic"), LOCTEXT("NavarraBlue", "纳瓦拉蓝金属漆")},
        {TEXT("20\" Pylon Arm Style"), LOCTEXT("PylonWheel", "20 英寸翼臂式")},
        {TEXT("20\" Parallel Spoke Style"), LOCTEXT("ParallelWheel", "20 英寸平行辐")},
        {TEXT("19\" V-Spoke Star"), LOCTEXT("StarWheel", "19 英寸 V 形星辐")},
        {TEXT("Brown Walnut Wood"), LOCTEXT("Walnut", "棕色胡桃木")},
        {TEXT("Gray Oak Natural"), LOCTEXT("Oak", "天然灰橡木")},
        {TEXT("Carbon Fiber"), LOCTEXT("Carbon", "碳纤维")},
        {TEXT("Atlas Beige"), LOCTEXT("Beige", "阿特拉斯米色")},
        {TEXT("Rock Gray"), LOCTEXT("Gray", "岩石灰")},
        {TEXT("Okapi Brown"), LOCTEXT("Brown", "奥卡皮棕")},
        {TEXT("Black"), LOCTEXT("Black", "黑色")},
        {TEXT("Ventilated"), LOCTEXT("Ventilated", "通风座椅")},
        {TEXT("Sport"), LOCTEXT("Sport", "运动座椅")}
    };
    const FText* Name = Variant ? Names.Find(Variant->GetDisplayText().ToString()) : nullptr;
    return Name ? *Name : FText::Format(LOCTEXT("NumberedOption", "选项 {0}"), FText::AsNumber(Index + 1));
}

TSharedRef<STextBlock> Label(FText Text, int32 Size, FLinearColor Color = TextColor, bool bBold = false)
{
    return SNew(STextBlock)
        .Text(Text)
        .Font(ShowroomFont(Size, bBold ? ECarFontWeight::Bold : ECarFontWeight::Medium))
        .ColorAndOpacity(Color);
}

TSharedRef<STextBlock> RegularLabel(FText Text, int32 Size, FLinearColor Color = Muted)
{
    return SNew(STextBlock)
        .Text(Text)
        .Font(ShowroomFont(Size, ECarFontWeight::Regular))
        .ColorAndOpacity(Color);
}

TSharedRef<SWidget> Thumbnail(UTexture2D* Texture, FVector2D Size = FVector2D(66, 55), FLinearColor Tint = FLinearColor::White);
TSharedRef<SWidget> RoundedThumbnail(UTexture2D* Texture, FVector2D Size, float CornerRadius = 14.0f,
    FLinearColor OutlineColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.14f), float OutlineWidth = 1.0f);

TSharedRef<SWidget> FitSingleLine(const TSharedRef<SWidget>& Inner)
{
    return SNew(SScaleBox)
        .Stretch(EStretch::ScaleToFit)
        .StretchDirection(EStretchDirection::DownOnly)
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [Inner];
}

TSharedRef<SWidget> HeaderOrbButton(UTexture2D* Icon, FText Tip, FOnClicked Click, bool bActive = false)
{
    const FLinearColor IconInk = bActive ? CarSpatialStyle::ObsidianInk : TextColor;
    return SNew(SBox).WidthOverride(44).HeightOverride(44)
    [
        SNew(SSpatialGlassButton)
        .ButtonStyle(bActive ? &CarSpatialStyle::PrimaryPillButton() : &CarSpatialStyle::CloseOrbButton())
        .ContentPadding(10)
        .CornerRadius(22.0f)
        .HoverScale(1.07f)
        .bLightActive(bActive)
        .ToolTip(Tip)
        .MetaData(MakeShared<FCockpitHintMetadata>(Tip))
        .OnClicked(MoveTemp(Click))
        [Thumbnail(Icon, FVector2D(22, 22), IconInk)]
    ];
}

TSharedRef<SWidget> Button(FText Title, FOnClicked Click, int32 Size = 20, bool bSelected = false, float VerticalPadding = 11,
    UTexture2D* Icon = nullptr, bool bPrimaryPill = false)
{
    const bool bUseLightPill = bPrimaryPill;
    const FLinearColor InkColor = bUseLightPill ? CarSpatialStyle::ObsidianInk
        : (bSelected ? CarSpatialStyle::GalleryAccent : TextColor);
    auto Contents = SNew(SHorizontalBox);
    if (Icon)
    {
        Contents->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 7, 0)
        [SNew(SBox).WidthOverride(21).HeightOverride(21)[Thumbnail(Icon, FVector2D(21, 21), InkColor)]];
    }
    Contents->AddSlot().AutoWidth().VAlign(VAlign_Center)
    [Label(Title, Size, InkColor, bUseLightPill || bSelected)];
    return SNew(SSpatialGlassButton)
        .ButtonStyle(bUseLightPill ? &CarSpatialStyle::PrimaryPillButton() : &CarSpatialStyle::GalleryButton(bSelected))
        .ContentPadding(FMargin(12, VerticalPadding))
        .CornerRadius(bUseLightPill ? 24.0f : 18.0f)
        .HoverScale(1.028f)
        .bLightActive(bUseLightPill)
        .MetaData(MakeShared<FCockpitHintMetadata>(Title))
        .OnClicked(MoveTemp(Click))
        [FitSingleLine(Contents)];
}

TSharedRef<SWidget> Frame(const TSharedRef<SWidget>& Content)
{
    return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryWindow).Padding(FMargin(24, 22))[Content];
}

TSharedRef<SWidget> Thumbnail(UTexture2D* Texture, FVector2D Size, FLinearColor Tint)
{
    if (!Texture)
    {
        return SNew(SBox);
    }
    const auto Brush = MakeShared<FSlateImageBrush>(Texture, Size);
    return SNew(SImage)
        .ColorAndOpacity(Tint)
        .Image_Lambda([Brush]() -> const FSlateBrush* { return &Brush.Get(); });
}

TSharedRef<SWidget> RoundedThumbnail(UTexture2D* Texture, FVector2D Size, float CornerRadius,
    FLinearColor OutlineColor, float OutlineWidth)
{
    if (!Texture)
    {
        return SNew(SBox);
    }
    const auto Brush = MakeShared<FSlateBrush>();
    Brush->DrawAs = ESlateBrushDrawType::RoundedBox;
    Brush->ImageType = ESlateBrushImageType::FullColor;
    Brush->ImageSize = FVector2f(static_cast<float>(Size.X), static_cast<float>(Size.Y));
    Brush->OutlineSettings = FSlateBrushOutlineSettings(CornerRadius, FSlateColor(OutlineColor), OutlineWidth);
    Brush->SetResourceObject(Texture);
    return SNew(SImage).Image_Lambda([Brush]() -> const FSlateBrush* { return &Brush.Get(); });
}

TSharedRef<SWidget> HairlineDivider(bool bVertical = false, float Length = 0.0f)
{
    if (bVertical)
    {
        return SNew(SBox).WidthOverride(1.25f).HeightOverride(Length > 0.0f ? Length : 36.0f)
            .VAlign(VAlign_Center)
            [SNew(SBorder).Padding(0).BorderImage(&CarSpatialStyle::Hairline)];
    }
    return SNew(SBox).HeightOverride(1.0f)
        [SNew(SBorder).Padding(0).BorderImage(&CarSpatialStyle::Hairline)];
}

TSharedRef<SWidget> GalleryHeader(const FText& Title, UTexture2D* CloseIcon, FOnClicked Close,
    const FText& Subtitle = FText::GetEmpty(), TSharedPtr<SWidget> TrailingControls = nullptr)
{
    if (Title.IsEmpty())
    {
        return HeaderOrbButton(CloseIcon, LOCTEXT("CloseSpatialWindow", "关闭面板"), MoveTemp(Close));
    }
    auto TitleBlock = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [Label(Title, 28, TextColor, true)];
    if (!Subtitle.IsEmpty())
    {
        TitleBlock->AddSlot().AutoHeight().Padding(0, 3, 0, 0)
        [RegularLabel(Subtitle, 16, CarSpatialStyle::GallerySubtle)];
    }
    auto HeaderRow = SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, 12, 0)[TitleBlock];
    if (TrailingControls.IsValid())
    {
        HeaderRow->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
        [TrailingControls.ToSharedRef()];
    }
    HeaderRow->AddSlot().AutoWidth().VAlign(VAlign_Center)
    [HeaderOrbButton(CloseIcon, LOCTEXT("CloseSpatialWindow", "关闭面板"), MoveTemp(Close))];
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[HeaderRow]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[HairlineDivider()];
}

TSharedRef<SWidget> DockTile(FText Title, UTexture2D* Icon, FOnClicked Click, bool bSelected, bool bDrivingWeather = false)
{
    const FLinearColor TileInk = bSelected ? CarSpatialStyle::ObsidianInk : TextColor;
    return SNew(SBox).HeightOverride(72).MinDesiredWidth(76)
    [
        SNew(SSpatialGlassButton)
        .ButtonStyle(&CarSpatialStyle::DockButton(bSelected))
        .ContentPadding(FMargin(6, 6))
        .CornerRadius(32.0f)
        .HoverScale(1.042f)
        .bLightActive(bSelected)
        .MetaData(MakeShared<FCockpitHintMetadata>(Title, bDrivingWeather))
        .OnClicked(MoveTemp(Click))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 3)
            [SNew(SBox).WidthOverride(29).HeightOverride(29)[Thumbnail(Icon, FVector2D(29, 29), TileInk)]]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Fill)
            [FitSingleLine(Label(Title, 17, TileInk, bSelected))]
        ]
    ];
}

TSharedRef<SWidget> PhotoCard(FText Title, UTexture2D* Texture, FOnClicked Click, bool bSelected, float Height, int32 FontSize)
{
    const FLinearColor FrameOutline = bSelected
        ? FLinearColor(FColor(248, 222, 178, 225))
        : FLinearColor(1.0f, 1.0f, 1.0f, 0.16f);
    return SNew(SSpatialGlassButton)
        .ButtonStyle(&CarSpatialStyle::GalleryButton(bSelected))
        .ContentPadding(FMargin(5))
        .CornerRadius(18.0f)
        .HoverScale(1.035f)
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        .MetaData(MakeShared<FCockpitHintMetadata>(Title))
        .OnClicked(MoveTemp(Click))
        [
            SNew(SOverlay)
            + SOverlay::Slot()
            [
                SNew(SBox).HeightOverride(Height + 16.0f)
                [RoundedThumbnail(Texture, FVector2D(160, Height + 16.0f), 13.0f, FrameOutline, bSelected ? 1.8f : 1.0f)]
            ]
            + SOverlay::Slot().VAlign(VAlign_Bottom).HAlign(HAlign_Fill).Padding(6, 0, 6, 6)
            [
                SNew(SBorder).BorderImage(&CarSpatialStyle::PhotoScrim).Padding(FMargin(8, 4))
                .Clipping(EWidgetClipping::ClipToBounds)
                .HAlign(HAlign_Fill).VAlign(VAlign_Center)
                [
                    FitSingleLine(
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, bSelected ? 5 : 0, 0)
                        [
                            SNew(SBox).WidthOverride(bSelected ? 6.5f : 0.0f).HeightOverride(6.5f)
                            .Visibility(bSelected ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
                            [SNew(SBorder).Padding(0).BorderImage(&CarSpatialStyle::GalleryActiveBadge)]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                        [Label(Title, FMath::Clamp(FontSize - 3, 15, 20), bSelected ? CarSpatialStyle::GalleryAccent : TextColor, bSelected)])
                ]
            ]
        ];
}

TSharedRef<SWidget> GalleryIconTile(FText Title, FText State, UTexture2D* Icon, FOnClicked Click, bool bSelected)
{
    const FLinearColor IconTint = bSelected ? CarSpatialStyle::ObsidianInk : TextColor;
    auto Content = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 1, 0, 7)
        [
            SNew(SBox).WidthOverride(50).HeightOverride(50)
            [
                SNew(SBorder).BorderImage(bSelected ? &CarSpatialStyle::GalleryActiveBadge : &CarSpatialStyle::GalleryIconBadge)
                .HAlign(HAlign_Center).VAlign(VAlign_Center)
                .Padding(10)[Thumbnail(Icon, FVector2D(28, 28), IconTint)]
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Fill)
        [FitSingleLine(Label(Title, 19, bSelected ? CarSpatialStyle::GalleryAccent : TextColor, bSelected))];
    if (!State.IsEmpty())
    {
        Content->AddSlot().AutoHeight().HAlign(HAlign_Fill).Padding(0, 2, 0, 0)
        [FitSingleLine(RegularLabel(State, 15, bSelected ? CarSpatialStyle::GalleryAccent : CarSpatialStyle::GallerySubtle))];
    }
    return SNew(SSpatialGlassButton)
        .ButtonStyle(&CarSpatialStyle::GalleryButton(bSelected))
        .ContentPadding(FMargin(6, 9))
        .CornerRadius(18.0f)
        .HoverScale(1.035f)
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Center)
        .MetaData(MakeShared<FCockpitHintMetadata>(State.IsEmpty() ? Title :
            FText::Format(LOCTEXT("TitleAndState", "{0} · {1}"), Title, State)))
        .OnClicked(MoveTemp(Click))
        [Content];
}

template <typename MakeTileType>
void AddGalleryGrid(SVerticalBox& Content, int32 Count, MakeTileType MakeTile, int32 Columns = 4)
{
    for (int32 Start = 0; Start < Count; Start += Columns)
    {
        const auto Row = SNew(SHorizontalBox);
        for (int32 Column = 0; Column < Columns; ++Column)
        {
            const int32 Index = Start + Column;
            Row->AddSlot().FillWidth(1).Padding(0, 0, Column + 1 == Columns ? 0 : 9, 0)
            [Index < Count ? MakeTile(Index) : TSharedRef<SWidget>(SNew(SBox))];
        }
        Content.AddSlot().AutoHeight().Padding(0, 0, 0, 8)[Row];
    }
}

bool MatchesResolvedCaptures(UVariant& Variant)
{
    bool bHasResolvedCapture = false;
    for (const UVariantObjectBinding* Binding : Variant.GetBindings())
    {
        for (UPropertyValue* Capture : Binding->GetCapturedProperties())
        {
            if (Capture->HasRecordedData() && Capture->Resolve())
            {
                if (!Capture->IsRecordedDataCurrent())
                {
                    return false;
                }
                bHasResolvedCapture = true;
            }
        }
    }
    return bHasResolvedCapture;
}

constexpr int32 ThumbTip = static_cast<int32>(EHandKeypoint::ThumbTip);
constexpr int32 IndexTip = static_cast<int32>(EHandKeypoint::IndexTip);
constexpr int32 WristJoint = static_cast<int32>(EHandKeypoint::Wrist);
constexpr int32 PalmJoint = static_cast<int32>(EHandKeypoint::Palm);
constexpr float WristShowDelay = 0.30f;
constexpr float WristHideDelay = 0.18f;
constexpr float WristTrackingGrace = 0.55f;

bool IsHandTracked(const FXRHandTrackingState& State)
{
    return State.bValid && State.TrackingStatus == ETrackingStatus::Tracked &&
        State.HandKeyLocations.Num() == EHandKeypointCount;
}

FVector GetPalmNormal(const FXRHandTrackingState& Hand, bool bRight)
{
    const FVector Wrist = Hand.HandKeyLocations[WristJoint];
    const FVector Index = Hand.HandKeyLocations[static_cast<int32>(EHandKeypoint::IndexProximal)];
    const FVector Little = Hand.HandKeyLocations[static_cast<int32>(EHandKeypoint::LittleProximal)];
    const FVector Along = ((Index + Little) * 0.5 - Wrist).GetSafeNormal();
    return FVector::CrossProduct(Along, Index - Little).GetSafeNormal() * (bRight ? 1.0 : -1.0);
}

bool IsLookingAtPalm(const FXRHandTrackingState& Hand, bool bRight, const FVector& Eye, const FVector& Direction)
{
    const FVector ToEye = (Eye - Hand.HandKeyLocations[PalmJoint]).GetSafeNormal();
    return FVector::DotProduct(Direction, -ToEye) >= 0.96 &&
        FVector::DotProduct(GetPalmNormal(Hand, bRight), ToEye) > 0.45;
}

TOptional<FVector> RaisedWristPosition(const FXRHandTrackingState& Hand, bool bRight, const FVector& Eye,
    const FVector& Forward, double WorldToMeters, bool bMenuOpen)
{
    if (!IsHandTracked(Hand))
    {
        return {};
    }
    const FVector Wrist = Hand.HandKeyLocations[WristJoint];
    const FVector Offset = Wrist - Eye;
    const FVector ToWrist = Offset.GetSafeNormal();
    const FVector HandBack = -GetPalmNormal(Hand, bRight);
    const double Range = Offset.Size() / WorldToMeters;
    if (Range < 0.22 || Range > 0.88 || Offset.Z > WorldToMeters * 0.08 ||
        Offset.Z < -WorldToMeters * (bMenuOpen ? 0.55 : 0.46) ||
        FVector::DotProduct(Forward, ToWrist) < (bMenuOpen ? 0.42 : 0.54) ||
        FVector::DotProduct(HandBack, -ToWrist) < (bMenuOpen ? 0.03 : 0.22))
    {
        return {};
    }
    // Lift the touch plane above the real hand and toward the wearer.
    const FVector TowardEye = (-Offset).GetSafeNormal2D();
    return Wrist + (FVector::UpVector * 0.16 + TowardEye * 0.060) * WorldToMeters;
}
}

UCarSpatialConfigurator::UCarSpatialConfigurator()
{
    PrimaryComponentTick.bCanEverTick = true;
}

void UCarSpatialConfigurator::Initialize()
{
#if !PLATFORM_ANDROID
    bWorldPanelsRequested = true;
#endif
    RoomTrackingOrigin = GetOwner()->GetActorTransform();
    Variants = LoadObject<ULevelVariantSets>(nullptr, TEXT("/Game/CarConfigurator/Shared/CarVariants.CarVariants"));
    if (!Variants)
    {
        UE_LOG(LogTemp, Error, TEXT("CarSpatial could not load CarVariants"));
        return;
    }

    Saved = Cast<UCarSpatialSave>(UGameplayStatics::LoadGameFromSlot(SaveSlot, 0));
    if (!Saved)
    {
        Saved = NewObject<UCarSpatialSave>(this);
    }

    Current.Options.Init(INDEX_NONE, Variants->GetNumVariantSets());
    FindCar();
    if (Vehicle)
    {
        Drive = NewObject<UCarVRDrive>(GetOwner());
        Drive->RegisterComponent();
        Drive->Initialize(Vehicle, ShowroomTransform);
        AudiDrive = Drive;
    }
    for (TActorIterator<ACarPicoWeather> It(GetWorld()); It; ++It)
    {
        Weather = *It;
        Weather->SetShadowVehicle(Vehicle);
        break;
    }
    for (int32 Group = 0; Group < Current.Options.Num(); ++Group)
    {
        UVariantSet* Set = Variants->GetVariantSet(Group);
        for (int32 Index = 0; Index < Set->GetNumVariants(); ++Index)
        {
            if (MatchesResolvedCaptures(*Set->GetVariant(Index)))
            {
                Current.Options[Group] = Index;
                break;
            }
        }
    }

    for (int32 Group = 0; Group < Current.Options.Num(); ++Group)
    {
        if (Current.Options[Group] == INDEX_NONE)
        {
            Select(Group, 0);
        }
    }
#if PLATFORM_ANDROID
    RestoreWheelFinishes();
    for (TActorIterator<AActor> Actor(GetWorld()); Actor; ++Actor)
    {
        ApplyMobileMeshes(**Actor);
    }
    BatchMobileHorizon();
    ApplyWheelFinishes();
#endif
    SpatialGlassMaterial = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRInput/M_SpatialGlassPanel.M_SpatialGlassPanel"));
    SpatialRayMaterial = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRInput/M_SpatialRayBeam.M_SpatialRayBeam"));
    UE_LOG(LogTemp, Display, TEXT("CarSpatial obsidian glass assets glass=%d ray=%d"),
        SpatialGlassMaterial != nullptr, SpatialRayMaterial != nullptr);
    Status = LOCTEXT("AimAndConfirmMenu", "看向右上方的展开菜单，捏合确认。");
    bVehiclePanelVisible = Vehicle != nullptr;
    Panels = {
        CreatePanel(TEXT("ExteriorPanel"), FIntPoint(546, 424), true),
        CreatePanel(TEXT("InteriorPanel"), FIntPoint(534, 620), true),
        CreatePanel(TEXT("PresetPanel"), FIntPoint(456, 368), true),
        CreatePanel(TEXT("ShowroomControls"), FIntPoint(916, 149), true),
        CreatePanel(TEXT("VehicleOperations"), FIntPoint(750, 485), true),
        CreatePanel(TEXT("ViewingPositions"), FIntPoint(680, 430), true)
    };
    Panels[4]->SetTranslucentSortPriority(1);
    Panels[ViewPanelIndex]->SetTranslucentSortPriority(1);
    Pointer = NewObject<UWidgetInteractionComponent>(GetOwner(), TEXT("GazePointer"));
    Pointer->InteractionDistance = 1000;
    Pointer->InteractionSource = EWidgetInteractionSource::Custom;
    Pointer->RegisterComponent();
    Pointer->PrimaryComponentTick.AddPrerequisite(this, PrimaryComponentTick);
    SpatialHoverAudio = LoadObject<USoundBase>(nullptr,
        TEXT("/Game/CarConfigurator/VRInput/Audio/SW_SpatialHover.SW_SpatialHover"));
    SpatialConfirmAudio = LoadObject<USoundBase>(nullptr,
        TEXT("/Game/CarConfigurator/VRInput/Audio/SW_SpatialConfirm.SW_SpatialConfirm"));
#if PLATFORM_ANDROID
    LoadSystemUICue("/product/media/audio/ui/Fx_State_Selected.wav", SystemHoverCue.Samples, SystemHoverCue.SampleRate);
    LoadSystemUICue("/product/media/audio/ui/Fx_Op_Click.wav", SystemConfirmCue.Samples, SystemConfirmCue.SampleRate);
#endif
    SpatialFeedbackAttenuation = NewObject<USoundAttenuation>(this);
    auto& FeedbackAttenuation = SpatialFeedbackAttenuation->Attenuation;
    FeedbackAttenuation.bAttenuate = true;
    FeedbackAttenuation.bSpatialize = true;
    FeedbackAttenuation.AttenuationShapeExtents = FVector(90, 0, 0);
    FeedbackAttenuation.FalloffDistance = 280;
#if PLATFORM_ANDROID
    AudiHornWave = LoadObject<USoundBase>(nullptr,
        TEXT("/Game/CarConfigurator/Shared/Audio/waves/Veh_Car_Audi_A5_2013_Horn_Short_01.Veh_Car_Audi_A5_2013_Horn_Short_01"));
    AudiHornAttenuation = NewObject<USoundAttenuation>(this);
    auto& HornAttenuation = AudiHornAttenuation->Attenuation;
    HornAttenuation.bAttenuate = true;
    HornAttenuation.bSpatialize = true;
    HornAttenuation.AttenuationShapeExtents = FVector(420, 0, 0);
    HornAttenuation.FalloffDistance = 1900;
#endif
    ControllerPointer = NewObject<UWidgetInteractionComponent>(GetOwner(), TEXT("ControllerPointer"));
    ControllerPointer->InteractionDistance = 1000;
    ControllerPointer->InteractionSource = EWidgetInteractionSource::Custom;
    ControllerPointer->VirtualUserIndex = 1;
    ControllerPointer->RegisterComponent();
    ControllerPointer->PrimaryComponentTick.AddPrerequisite(this, PrimaryComponentTick);
    ControllerRay = NewObject<UStaticMeshComponent>(GetOwner(), TEXT("ControllerRay"));
    ControllerRay->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
    if (SpatialRayMaterial)
    {
        ControllerRay->SetMaterial(0, SpatialRayMaterial);
    }
    ControllerRay->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ControllerRay->SetCastShadow(false);
    ControllerRay->SetVisibility(false);
    ControllerRay->RegisterComponent();
    HandMenuEntry = CreatePanel(TEXT("HandMenuEntry"), FIntPoint(192, 144), true);
    HandMenuEntry->SetTranslucentSortPriority(3);
    const auto MenuHoverStart = MakeShared<double>(-1.0);
    const auto Launcher = SNew(SSpatialGlassButton)
        .ButtonStyle(&CarSpatialStyle::LauncherButton())
        .ContentPadding(0)
        .CornerRadius(42.0f)
        .HoverScale(1.075f)
        .OnHovered(FSimpleDelegate::CreateLambda([MenuHoverStart] { *MenuHoverStart = FPlatformTime::Seconds(); }))
        .OnUnhovered(FSimpleDelegate::CreateLambda([MenuHoverStart] { *MenuHoverStart = -1.0; }))
        .OnClicked(FOnClicked::CreateWeakLambda(this, [this]
        {
            ToggleWorldPanels();
            return FReply::Handled();
        }))
        [
            SNew(SBox).WidthOverride(44).HeightOverride(44)
            [
                SNew(SWidgetSwitcher).WidgetIndex_Lambda([this] { return bWorldPanelsRequested ? 1 : 0; })
                + SWidgetSwitcher::Slot()[Thumbnail(GetGalleryTexture(TEXT("GlyphMenu")), FVector2D(44, 44), TextColor)]
                + SWidgetSwitcher::Slot()[Thumbnail(GetGalleryTexture(TEXT("GlyphClose")), FVector2D(44, 44), TextColor)]
            ]
        ];
    SetMenuWidget(HandMenuEntry,
        SNew(SOverlay)
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
        [SNew(SBox).WidthOverride(84).HeightOverride(84)[Launcher]]
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom)
        [
            SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryCaption).Padding(FMargin(14, 4))
            .Visibility_Lambda([this, MenuHoverStart]
            {
                return (!bWorldPanelsRequested && !OutsideSeat.IsSet()) ||
                    (*MenuHoverStart >= 0 && FPlatformTime::Seconds() - *MenuHoverStart >= 0.30)
                    ? EVisibility::HitTestInvisible : EVisibility::Hidden;
            })
            [
                SNew(STextBlock).Font(ShowroomFont(16, ECarFontWeight::Medium)).ColorAndOpacity(TextColor)
                .Text_Lambda([this]
                {
                    return bWorldPanelsRequested ? LOCTEXT("CloseWorldPanel", "收起菜单") : LOCTEXT("OpenWorldPanel", "展开菜单");
                })
            ]
        ]);
    IgnitionMarker = CreatePanel(TEXT("CockpitHint"), FIntPoint(330, 57), true);
    IgnitionMarker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    IgnitionMarker->SetTranslucentSortPriority(6);
    IgnitionMarker->SetWorldScale3D(FVector(0.044 * GetWorld()->GetWorldSettings()->WorldToMeters / (100.0 * MenuRasterScale)));
    IgnitionLeader = NewObject<UStaticMeshComponent>(GetOwner(), TEXT("IgnitionLeader"));
    IgnitionLeader->SetStaticMesh(ControllerRay->GetStaticMesh());
    IgnitionLeader->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    IgnitionLeader->SetCastShadow(false);
    IgnitionLeader->SetVisibility(false);
    IgnitionLeader->RegisterComponent();
    SetMenuWidget(IgnitionMarker, SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryCaption).Padding(0).HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(STextBlock).Font(ShowroomFont(21)).ColorAndOpacity(TextColor).Text_Lambda([this]
            {
                return CockpitHint;
            })
        ]);
    if (Vehicle && Drive)
    {
        Cabin = NewObject<UCarVRCabin>(GetOwner());
        Cabin->RegisterComponent();
        Cabin->Initialize(Vehicle, Drive, ShowroomTransform, CreatePanel(TEXT("InstrumentLCD"), FIntPoint(500, 373)));
    }
    Yu7DriveDisplay = CreatePanel(TEXT("Yu7DriveDisplay"), FIntPoint(720, 118), true);
    Yu7DriveDisplay->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Yu7DriveDisplay->SetRedrawTime(0.10f);
    SetMenuWidget(Yu7DriveDisplay, SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryWindow).Padding(12).VAlign(VAlign_Center)
        [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(10, 0, 10, 0)
            [SNew(STextBlock).Font(ShowroomFont(24)).ColorAndOpacity(TextColor)
                .Text_Lambda([this] { return Yu7DisplayText; })]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [SNew(SBox).WidthOverride(196)
                [Button(LOCTEXT("Yu7SwitchToAudi", "切换奥迪 A5"), FOnClicked::CreateWeakLambda(this, [this]
                {
                    SelectComparisonModel(false);
                    return FReply::Handled();
                }), 24, true, 12, nullptr, true)]]]);

    if (Vehicle && Vehicle->GetRootComponent())
    {
        const FVector DriverEyeLocal = ShowroomTransform.InverseTransformPosition(Views[DriverViewIndex].Position);

        AudiGearSelector = CreatePanel(TEXT("AudiGearSelector"), FIntPoint(396, 154), true);
        AudiGearSelector->AttachToComponent(Vehicle->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
        const FVector GearPosLocal = ShowroomTransform.InverseTransformPosition(FVector(3.5, -93.5, 78.5));
        AudiGearSelector->SetRelativeLocationAndRotation(GearPosLocal, (DriverEyeLocal - GearPosLocal).Rotation());
        AudiGearSelector->SetRelativeScale3D(FVector(0.038 / MenuRasterScale));
        AudiGearSelector->SetTranslucentSortPriority(5);
        AudiGearSelector->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        SetMenuWidget(AudiGearSelector, BuildAudiGearSelector());

        DriveEventCard = CreatePanel(TEXT("DriveEventCard"), FIntPoint(560, 290), true);
        DriveEventCard->AttachToComponent(Vehicle->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
        // Place at the exact proven open-cabin depth (~36 cm ahead of driver eye, same plane as cockpit Panels[4]) so it never clips into the dashboard, steering rim, or windshield.
        const FVector CardPosLocal = ShowroomTransform.InverseTransformPosition(FVector(36.0, -88.0, 110.0));
        DriveEventCard->SetRelativeLocationAndRotation(CardPosLocal, (DriverEyeLocal - CardPosLocal).Rotation());
        DriveEventCard->SetRelativeScale3D(FVector(0.034 / MenuRasterScale));
        DriveEventCard->SetTranslucentSortPriority(7);
        DriveEventCard->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
    WristMenu = CreatePanel(TEXT("WristQuickMenu"), FIntPoint(480, 300), true);
    WristMenu->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    WristMenu->SetTranslucentSortPriority(5);
    WristMenu->SetWorldScale3D(FVector(0.048 * GetWorld()->GetWorldSettings()->WorldToMeters / (100.0 * MenuRasterScale)));
    SetMenuWidget(WristMenu, BuildWristMenu());
    for (UWidgetComponent* Panel : Panels)
    {
        CreateMoveHandle(Panel);
    }
    CreateMoveHandle(HandMenuEntry);
    CreateMoveHandle(WristMenu);
    CreateMoveHandle(Yu7DriveDisplay);
    RefreshPanels();
    UpdateExteriorOcclusion();
    ApplyRenderProfile();
}

void UCarSpatialConfigurator::ApplyMobileMeshes(AActor& Actor)
{
#if PLATFORM_ANDROID
    TInlineComponentArray<UStaticMeshComponent*> Meshes(&Actor);
    for (UStaticMeshComponent* Component : Meshes)
    {
        UStaticMesh* Mesh = Component->GetStaticMesh();
        if (!Mesh || !Mesh->GetPathName().StartsWith(TEXT("/Game/CarConfigurator/")))
        {
            continue;
        }
        if (Mesh->GetFName() == TEXT("SM_SaltFlatCracks_02") && Mesh->GetNumLODs() > 1)
        {
            Component->SetForcedLodModel(2);
            Component->SetCastShadow(false);
        }
        if (Mesh->GetFName() == TEXT("SM_Windshieldinner"))
        {
            const UMaterialInterface* Glass = Component->GetMaterial(0);
            if (Glass && Glass->GetFName() == TEXT("MI_Glass_Windshield_Int"))
            {
                if (UMaterialInstanceDynamic* InteriorGlass = Component->CreateDynamicMaterialInstance(0))
                {
                    const FName Opacity(TEXT("Opacity"));
                    const FName Tint(TEXT("TintGradientIntensity"));
                    InteriorGlass->SetScalarParameterValue(Opacity, InteriorGlass->K2_GetScalarParameterValue(Opacity) * 0.43f);
                    InteriorGlass->SetScalarParameterValue(Tint, InteriorGlass->K2_GetScalarParameterValue(Tint) * 0.30f);
                    UE_LOG(LogTemp, Display, TEXT("CarSpatial reduced inner windshield tint"));
                }
            }
        }
        if (Mesh->GetFName() == TEXT("SM_Infoscreen"))
        {
            for (int32 Index = 0; Index < Component->GetNumMaterials(); ++Index)
            {
                const UMaterialInterface* Material = Component->GetMaterial(Index);
                if (Material && Material->GetFName() == TEXT("MI_Plastic_Glossy_Infotainment"))
                {
                    if (UMaterialInstanceDynamic* DisplayMaterial = Component->CreateDynamicMaterialInstance(Index))
                    {
                        DisplayMaterial->SetScalarParameterValue(TEXT("Roughness Min"), 0.27f);
                        DisplayMaterial->SetScalarParameterValue(TEXT("Roughness Max"), 0.38f);
                        DisplayMaterial->SetScalarParameterValue(TEXT("Clear Coat Amount"), 0.08f);
                    }
                }
            }
        }
        if (Mesh->GetPathName().StartsWith(TEXT("/Game/CarConfigurator/VRMeshes/")))
        {
            continue;
        }
        const FName Part = Mesh->GetFName();
        if (&Actor == Vehicle.Get() && (Part == TEXT("SM_Doormainleft") || Part == TEXT("SM_Doormainright")))
        {
            // The factory normals keep wide clearcoat highlights continuous along the door skin.
            continue;
        }
        TObjectPtr<UStaticMesh>* Replacement = MobileMeshes.Find(Mesh);
        if (!Replacement)
        {
            const FString Name = Mesh->GetName();
            const FString Package = TEXT("/Game/CarConfigurator/VRMeshes/") + Name;
            auto* Mobile = FPackageName::DoesPackageExist(Package)
                ? LoadObject<UStaticMesh>(nullptr, *(Package + TEXT(".") + Name))
                : nullptr;
            Replacement = &MobileMeshes.Add(Mesh, Mobile);
        }
        if (*Replacement)
        {
            if (&Actor == Vehicle.Get() &&
                (Part == TEXT("SM_Rimafrontleft") || Part == TEXT("SM_Rimafrontright") ||
                 Part == TEXT("SM_Tireafrontleft") || Part == TEXT("SM_Tireafrontright")))
            {
                WheelOriginalMeshes.Add(Component, Mesh);
                if (bWheelCloseup)
                {
                    continue;
                }
            }
            const bool bCabinDetail = &Actor == Vehicle.Get() &&
                (Part == TEXT("SM_Dashcenter") || Part == TEXT("SM_Dashmain") ||
                 Mesh->GetFName() == TEXT("SM_Steeringwheel") ||
                 Mesh->GetFName() == TEXT("SM_Centerconsolecontrol") ||
                 Mesh->GetFName() == TEXT("SM_Doorpanelintleft"));
            if (bCabinDetail)
            {
                CabinOriginalMeshes.Add(Component, Mesh);
                if (OutsideSeat.IsSet())
                {
                    continue;
                }
            }
            const EComponentMobility::Type Mobility = Component->Mobility;
            if (Mobility == EComponentMobility::Static)
            {
                Component->SetMobility(EComponentMobility::Movable);
            }
            Component->SetStaticMesh(Replacement->Get());
            if (Part == TEXT("SM_Frontgrill"))
            {
                const int32 Slats = Component->GetMaterialIndex(TEXT("grillBlack"));
                if (Slats != INDEX_NONE)
                {
                    if (UMaterialInstanceDynamic* Grille = Component->CreateDynamicMaterialInstance(Slats))
                    {
                        Grille->SetScalarParameterValue(TEXT("Normal Intensity"), 0.24f);
                        Grille->SetScalarParameterValue(TEXT("Roughness Min"), 0.58f);
                        Grille->SetScalarParameterValue(TEXT("Roughness Max"), 0.71f);
                        Grille->SetScalarParameterValue(TEXT("Clear Coat Amount"), 0.0f);
                    }
                }
            }
            if (Mobility == EComponentMobility::Static)
            {
                Component->SetMobility(Mobility);
            }
            if (Part.ToString().StartsWith(TEXT("SM_BGMountain_")) && Component->GetStaticMesh()->GetNumLODs() > 1)
            {
                Component->SetForcedLodModel(2);
                Component->SetCastShadow(false);
            }
        }
    }
#endif
}

void UCarSpatialConfigurator::BatchMobileHorizon()
{
#if PLATFORM_ANDROID
    struct FHorizonGroup
    {
        ULevel* Level = nullptr;
        UStaticMesh* Mesh = nullptr;
        UMaterialInterface* Material = nullptr;
        int32 ForcedLod = 0;
        bool bHideInMixedReality = false;
        TArray<UStaticMeshComponent*> Parts;
    };
    TArray<FHorizonGroup> Groups;
    TMap<UMaterialInterface*, UMaterialInterface*> InstancedMaterials;
    const FName BackdropTag(TEXT("VRBackdrop"));
    for (TActorIterator<AActor> Actor(GetWorld()); Actor; ++Actor)
    {
        const bool bHideInMixedReality = Actor->ActorHasTag(BackdropTag);
        for (UStaticMeshComponent* Part : TInlineComponentArray<UStaticMeshComponent*>(*Actor))
        {
            UStaticMesh* Mesh = Part->GetStaticMesh();
            if (!Mesh || !Mesh->GetName().StartsWith(TEXT("SM_BGMountain_")) ||
                Part->Mobility != EComponentMobility::Static || !Part->ShouldRender() || Part->CastShadow ||
                Part->GetNumMaterials() != 1 || Part->GetOverlayMaterial() || !Part->GetCustomPrimitiveData().Data.IsEmpty() ||
                Part->IsA<UInstancedStaticMeshComponent>() || Part->GetComponentTransform().GetDeterminant() <= 0.0)
            {
                continue;
            }
            ULevel* Level = Actor->GetLevel();
            UMaterialInterface* SourceMaterial = Part->GetMaterial(0);
            if (!SourceMaterial || !SourceMaterial->GetPathName().StartsWith(
                TEXT("/Game/CarConfigurator/Configurator/Art/SaltFlats/BGMountains/Materials/MI_BGMountain_")))
            {
                continue;
            }
            UMaterialInterface** Cached = InstancedMaterials.Find(SourceMaterial);
            if (!Cached)
            {
                const FString Name = SourceMaterial->GetName() + TEXT("_Instanced");
                const FString Path = TEXT("/Game/CarConfigurator/VRWeather/Horizon/") + Name + TEXT(".") + Name;
                UMaterialInterface* Copy = LoadObject<UMaterialInterface>(nullptr, *Path);
                Cached = &InstancedMaterials.Add(SourceMaterial,
                    Copy && Copy->CheckMaterialUsage_Concurrent(MATUSAGE_InstancedStaticMeshes) ? Copy : nullptr);
            }
            UMaterialInterface* Material = *Cached;
            if (!Material)
            {
                continue;
            }
            FHorizonGroup* Group = Groups.FindByPredicate([&](const FHorizonGroup& Candidate)
            {
                return Candidate.Level == Level && Candidate.Mesh == Mesh && Candidate.Material == Material &&
                    Candidate.ForcedLod == Part->ForcedLodModel && Candidate.bHideInMixedReality == bHideInMixedReality;
            });
            if (!Group)
            {
                Group = &Groups.Add_GetRef({Level, Mesh, Material, Part->ForcedLodModel, bHideInMixedReality, {}});
            }
            Group->Parts.Add(Part);
        }
    }

    for (const FHorizonGroup& Group : Groups)
    {
        if (Group.Parts.Num() < 2)
        {
            continue;
        }
        FActorSpawnParameters Spawn;
        Spawn.OverrideLevel = Group.Level;
        AActor* Batch = GetWorld()->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
        if (!Batch)
        {
            continue;
        }
        if (Group.bHideInMixedReality)
        {
            Batch->Tags.Add(BackdropTag);
        }
        auto* Instances = NewObject<UInstancedStaticMeshComponent>(Batch);
        Batch->SetRootComponent(Instances);
        Batch->AddInstanceComponent(Instances);
        Instances->SetMobility(EComponentMobility::Static);
        Instances->SetStaticMesh(Group.Mesh);
        Instances->SetMaterial(0, Group.Material);
        Instances->SetForcedLodModel(Group.ForcedLod);
        Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Instances->SetGenerateOverlapEvents(false);
        Instances->SetCanEverAffectNavigation(false);
        Instances->SetCastShadow(false);

        TArray<FTransform> Transforms;
        Transforms.Reserve(Group.Parts.Num());
        for (UStaticMeshComponent* Part : Group.Parts)
        {
            Transforms.Add(Part->GetComponentTransform());
        }
        Instances->AddInstances(Transforms, false, true, false);
        Instances->RegisterComponent();
        if (!Instances->IsRegistered() || Instances->GetInstanceCount() != Group.Parts.Num())
        {
            Batch->Destroy();
            continue;
        }
        HorizonBatches.Add(Instances);
        for (UStaticMeshComponent* Part : Group.Parts)
        {
            HorizonSources.Add(Part);
        }
    }
    SetMobileHorizonBatched(true);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial mobile horizon sources=%d batches=%d"), HorizonSources.Num(), HorizonBatches.Num());
#endif
}

void UCarSpatialConfigurator::SetMobileHorizonBatched(bool bBatched)
{
    for (const TWeakObjectPtr<UStaticMeshComponent>& Source : HorizonSources)
    {
        if (UStaticMeshComponent* Part = Source.Get())
        {
            Part->SetVisibility(!bBatched);
        }
    }
    for (const TWeakObjectPtr<UStaticMeshComponent>& Batch : HorizonBatches)
    {
        if (UStaticMeshComponent* Instances = Batch.Get())
        {
            Instances->SetVisibility(bBatched);
        }
    }
}

void UCarSpatialConfigurator::FindCar()
{
    UVariantSet* Paint = Variants->GetVariantSet(0);
    if (!Paint || !Paint->GetVariant(0))
    {
        return;
    }
    for (const UVariantObjectBinding* Binding : Paint->GetVariant(0)->GetBindings())
    {
        AActor* Actor = Cast<AActor>(Binding->GetObject());
        if (Actor && Actor->GetClass()->GetName().Contains(TEXT("AudiA5")))
        {
            Vehicle = Actor;
            ShowroomTransform = Vehicle->GetActorTransform();
#if PLATFORM_ANDROID
            // The rig animates the showroom car. Cockpit contacts and driving use their own queries.
            for (UPrimitiveComponent* Part : TInlineComponentArray<UPrimitiveComponent*>(Vehicle))
            {
                if (Part->GetFName() == TEXT("ControlRig"))
                {
                    Part->SetGenerateOverlapEvents(false);
                    break;
                }
            }
            TInlineComponentArray<UStaticMeshComponent*> Meshes(Vehicle);
            for (UStaticMeshComponent* Component : Meshes)
            {
                Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                if (Component->IsVisible() && EnclosedTrunkParts.Contains(Component->GetFName()))
                {
                    RearCompartmentMeshes.Add(Component);
                }
                if (Component->Bounds.SphereRadius < 17.0 ||
                    (Component->GetStaticMesh() && InteriorOnlyShadowCasters.Contains(Component->GetStaticMesh()->GetFName())))
                {
                    Component->SetCastShadow(false);
                }
            }
            UpdateRearCompartmentVisibility();
            // The showroom must render the gameplay animation mesh. The map also contains a
            // single-frame cinematic roof that otherwise covers it during and after animation.
            if (auto* AnimatedRoof = FindObjectFast<USkeletalMeshComponent>(Vehicle, TEXT("ConvertibleTop")))
            {
                if (auto* CinematicRoof = FindObjectFast<USkeletalMeshComponent>(Vehicle, TEXT("ConvertibleTopCine")))
                {
                    AnimatedRoof->SetVisibility(true);
                    CinematicRoof->SetVisibility(false);
                }
            }
            GetWorld()->GetTimerManager().SetTimer(VehicleClothIdleTimer,
                FTimerDelegate::CreateUObject(this, &UCarSpatialConfigurator::SetVehicleClothActive, false), 6.0f, false);
            TInlineComponentArray<USkeletalMeshComponent*> PoseMeshes(Vehicle);
            for (USkeletalMeshComponent* PoseMesh : PoseMeshes)
            {
                if (PoseMesh->IsComponentTickEnabled())
                {
                    VehiclePoseMeshes.Add(PoseMesh);
                }
            }
            GetWorld()->GetTimerManager().SetTimer(VehiclePoseIdleTimer,
                FTimerDelegate::CreateUObject(this, &UCarSpatialConfigurator::SetVehiclePoseTickEnabled, false), 7.0f, false);
#endif
            return;
        }
    }
}

UWidgetComponent* UCarSpatialConfigurator::CreatePanel(FName Name, FIntPoint Size, bool bMenuText)
{
    auto* Panel = NewObject<UWidgetComponent>(GetOwner(), Name);
    const double RasterScale = bMenuText ? MenuRasterScale : 1.0;
    Panel->SetWidgetSpace(EWidgetSpace::World);
    Panel->SetDrawSize(FVector2D(Size) * RasterScale);
#if PLATFORM_ANDROID
    Panel->SetRedrawTime(1.0f / (bMenuText ? 24.0f : 30.0f));
#endif
    Panel->SetRelativeScale3D(FVector(0.147 / RasterScale));
    Panel->SetBlendMode(EWidgetBlendMode::Transparent);
    Panel->SetBackgroundColor(FLinearColor::Transparent);
    if (bMenuText && SpatialGlassMaterial)
    {
        Panel->SetMaterial(0, SpatialGlassMaterial);
    }
    Panel->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Panel->SetCollisionResponseToAllChannels(ECR_Ignore);
    Panel->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
    Panel->SetGenerateOverlapEvents(false);
    Panel->SetWindowFocusable(false);
    Panel->SetVisibility(false);
    Panel->RegisterComponent();
    return Panel;
}

void UCarSpatialConfigurator::CreateMoveHandle(UWidgetComponent* Window)
{
    const FName Name(*FString::Printf(TEXT("%sMoveHandle"), *Window->GetName()));
    UWidgetComponent* Handle = CreatePanel(Name, FIntPoint(168, 48));
    MoveHandles.Add(Handle);
    Handle->AttachToComponent(Window, FAttachmentTransformRules::KeepRelativeTransform);
    Handle->SetRelativeScale3D(FVector(MenuRasterScale));
    Handle->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Handle->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
    Handle->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
    Handle->SetTranslucentSortPriority(Window == WristMenu ? 6 : 4);
    Handle->SetManuallyRedraw(true);
    Handle->SetSlateWidget(SNew(SWindowMoveDot)
        .Grabbed_Lambda([this, Handle] { return WindowDrag && WindowDrag->Handle == Handle; })
        .OnHoverChanged_Lambda([this, Handle] { DrawInteractionFeedback(Handle); }));
}

bool UCarSpatialConfigurator::CanMoveWindows() const
{
    return !bDriverSeated || !Drive || (Drive->IsParked() && !Drive->HasWheelGrip() && !Drive->IsHoldingSelector());
}

bool UCarSpatialConfigurator::IsAudiDriving() const
{
    return bDriverSeated && Drive && !Drive->IsElectric() && !Drive->IsParked();
}

bool UCarSpatialConfigurator::ShouldShowAudiWelcome() const
{
    return bShowroomStart && bVehiclePanelVisible && !bViewPanelVisible && !bCabinPanelsCollapsed &&
        UsesAudiExteriorLayout() && GalleryViewIndex <= 0 &&
        !bWeatherPanelVisible && !bDriveMapPanelVisible && !IsGuideOpen() && !IsExplodedViewOpen() &&
        GetWorld()->GetSubsystem<UCarDriveMap>()->GetSelected() == ECarDriveMap::Showroom;
}

void UCarSpatialConfigurator::UpdateMoveHandles()
{
    const bool bCanMove = CanMoveWindows();
    for (UWidgetComponent* Handle : MoveHandles)
    {
        const auto* Window = CastChecked<UWidgetComponent>(Handle->GetAttachParent());
        const bool bVisible = Window->IsVisible() && bCanMove;
        if (Handle->IsVisible() != bVisible)
        {
            Handle->SetVisibility(bVisible);
            Handle->SetCollisionEnabled(bVisible ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
            if (bVisible)
            {
                Handle->RequestRedraw();
            }
        }
        if (bVisible)
        {
            const FVector2D Size = Window->GetDrawSize();
            const double Side = OutsideSeat.IsSet() && Window == Panels[3] ? -0.32 * Size.X : 0.0;
            const FVector Offset(0, Side, -0.5 * (Size.Y + Handle->GetDrawSize().Y * MenuRasterScale) - 5 * MenuRasterScale);
            if (!Handle->GetRelativeLocation().Equals(Offset))
            {
                Handle->SetRelativeLocation(Offset);
            }
        }
    }
}

UWidgetComponent* UCarSpatialConfigurator::GetMoveHandle(const FHitResult& Hit) const
{
    auto* Handle = Cast<UWidgetComponent>(Hit.GetComponent());
    return Handle && MoveHandles.Contains(Handle) ? Handle : nullptr;
}

void UCarSpatialConfigurator::BeginWindowDrag(UWidgetComponent* Handle, const FVector& Grip, int32 Hand, double RayDistance)
{
    auto* Window = CastChecked<UWidgetComponent>(Handle->GetAttachParent());
    const FVector Eye = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation();
    if (!PlacedWindows.Contains(Window) && (Window == WristMenu || Window == Yu7DriveDisplay))
    {
        SetWindowReadabilityReference(Window, Eye, Window->GetComponentScale().X);
    }
    const double Gain = Hand == INDEX_NONE ? 1.0 : FMath::Clamp(
        FVector::Dist(Eye, Window->GetComponentLocation()) / FMath::Max(1.0, FVector::Dist(Eye, Grip)), 1.0, 2.5);
    WindowDrag = FWindowDrag{Handle, Window->GetComponentTransform(), Grip, Gain, RayDistance, Hand};
    const bool bIndependentVehiclePanel = !bMixedReality && Window == Panels[4] && bVehiclePanelVisible &&
        !bWeatherPanelVisible && !bDriveMapPanelVisible && !ShowsExplodedControls();
    if (!bIndependentVehiclePanel && UsesAudiExteriorLayout() && Panels[3]->IsVisible() &&
        (Window == Panels[4] || (bExteriorOptionsVisible && Window == Panels[AudiOptionsPage])))
    {
        WindowDrag->DockOriginal = Panels[3]->GetComponentTransform();
    }
    if (auto Bar = StaticCastSharedPtr<SWindowMoveDot>(Handle->GetSlateWidget()))
    {
        Bar->NotifyGrabChanged();
    }
    DrawInteractionFeedback(Handle);
}

void UCarSpatialConfigurator::MoveGrabbedWindow(const FVector& Grip, float DeltaTime)
{
    FWindowDrag& Grab = WindowDrag.GetValue();
    const FVector Motion = (Grip - Grab.FirstGrip) * Grab.Gain;
    const double WorldToMeters = GetWorld()->GetWorldSettings()->WorldToMeters;
    Grab.bMoved |= Motion.SizeSquared() >= FMath::Square(0.018 * WorldToMeters);
    if (!Grab.bMoved)
    {
        return;
    }
    Grab.FilteredMotion = FMath::VInterpTo(Grab.FilteredMotion, Motion, DeltaTime, 32.0f);

    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FVector Offset = Grab.Original.GetLocation() + Grab.FilteredMotion - Eye;
    const double ViewYaw = Camera->GetComponentRotation().Yaw;
    const FRotator Target = Offset.Rotation();
    const double Yaw = ViewYaw + FMath::Clamp(FRotator::NormalizeAxis(Target.Yaw - ViewYaw), -72.0, 72.0);
    const double Pitch = FMath::Clamp(FRotator::NormalizeAxis(Target.Pitch), -62.0, 62.0);
    const double MaxReach = IsAudiXRCockpit() ? 0.62 : (OutsideSeat.IsSet() ? 1.25 : 4.0);
    const double Range = FMath::Clamp(Offset.Size(), 0.30 * WorldToMeters, MaxReach * WorldToMeters);
    const FVector Position = Eye + FRotator(Pitch, Yaw, 0).Vector() * Range;
    auto* Window = CastChecked<UWidgetComponent>(Grab.Handle->GetAttachParent());
    const FRotator Rotation = (Eye - Position).Rotation();
    if (UsesAudiExteriorLayout() && (Panels.Contains(Window) || Window == HandMenuEntry))
    {
        const double Scale = Grab.Original.GetScale3D().X;
        const double Fit = FitAudiExteriorWindow(Window, Eye, Position, Rotation, Scale);
        Window->SetWorldScale3D(FVector(Scale * Fit));
        Window->SetWorldLocationAndRotation(FMath::Lerp(Eye, Position, Fit), Rotation);
    }
    else
    {
        Window->SetWorldLocationAndRotation(Position, Rotation);
    }
    if (Grab.DockOriginal)
    {
        Panels[3]->SetWorldLocation(Grab.DockOriginal->GetLocation() +
            Window->GetComponentLocation() - Grab.Original.GetLocation());
    }
}

void UCarSpatialConfigurator::FinishWindowDrag(bool bPlace)
{
    if (!WindowDrag)
    {
        return;
    }
    const FWindowDrag Grab = WindowDrag.GetValue();
    WindowDrag.Reset();
    auto* Window = CastChecked<UWidgetComponent>(Grab.Handle->GetAttachParent());
    if (bPlace && Grab.bMoved)
    {
        PlacedWindows.Add(Window);
        if (Grab.DockOriginal)
        {
            PlacedWindows.Add(Panels[3].Get());
        }
        if (UsesAudiExteriorLayout() && (Panels.Contains(Window) || Window == HandMenuEntry))
        {
            const FVector Eye = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation();
            SetWindowReadabilityReference(Window, Eye, Window->GetComponentScale().X);
        }
        if (Window == WristMenu)
        {
            WristOwner = INDEX_NONE;
        }
    }
    else
    {
        Window->SetWorldTransform(Grab.Original);
        if (Grab.DockOriginal)
        {
            Panels[3]->SetWorldTransform(*Grab.DockOriginal);
        }
    }
    if (auto Bar = StaticCastSharedPtr<SWindowMoveDot>(Grab.Handle->GetSlateWidget()))
    {
        Bar->NotifyGrabChanged();
    }
    DrawInteractionFeedback(Grab.Handle);
}

void UCarSpatialConfigurator::ResetWindowPositions()
{
    FinishWindowDrag(false);
    if (PlacedWindows.Contains(WristMenu.Get()))
    {
        CloseWristMenu();
    }
    if (Yu7DisplayDefault && PlacedWindows.Contains(Yu7DriveDisplay.Get()))
    {
        Yu7DriveDisplay->SetRelativeTransform(*Yu7DisplayDefault);
    }
    PlacedWindows.Reset();
    WindowReadability.Reset();
    MenuAnchorForward = FVector::ZeroVector;
    bPanelsReady = false;
}

TOptional<FTransform> UCarSpatialConfigurator::GetAudiCockpitMenuAnchor() const
{
    if (!OutsideSeat.IsSet() || !Vehicle || IsYu7Comparison() || GalleryViewIndex < 0 ||
        GalleryViewIndex >= UE_ARRAY_COUNT(Views) || !Views[GalleryViewIndex].bCabin)
    {
        return {};
    }
    const FVector SeatEye = Vehicle->GetActorTransform().TransformPosition(
        ShowroomTransform.InverseTransformPosition(Views[GalleryViewIndex].Position));
    const double Yaw = (-Vehicle->GetActorForwardVector()).Rotation().Yaw;
    return FTransform(FRotator(0, Yaw, 0), SeatEye);
}

bool UCarSpatialConfigurator::UsesAudiExteriorLayout() const
{
    return Vehicle && !OutsideSeat.IsSet() && !bMixedReality && !IsYu7Comparison();
}

bool UCarSpatialConfigurator::IsAudiWheelView() const
{
    return GalleryViewIndex == WheelViewIndex && UsesAudiExteriorLayout();
}

double UCarSpatialConfigurator::FitAudiExteriorWindow(const UWidgetComponent* Window, const FVector& Eye,
    const FVector& Position, const FRotator& Rotation, double Scale) const
{
    if (!Vehicle)
    {
        return 1.0;
    }
    const FTransform Car = Vehicle->GetActorTransform();
    const auto InShowroom = [&](const FVector& Point)
    {
        return ShowroomTransform.TransformPosition(Car.InverseTransformPosition(Point));
    };
    const FVector Viewer = InShowroom(Eye);
    const FVector Center = InShowroom(Position);
    const FRotationMatrix Plane(Rotation);
    const FVector2D Half = Window->GetDrawSize() * (0.5 * Scale);
    const FVector Width = InShowroom(Position + Plane.GetUnitAxis(EAxis::Y) * Half.X) - Center;
    // Include the drag handle underneath the window when checking the full footprint.
    const FVector Height = InShowroom(Position + Plane.GetUnitAxis(EAxis::Z) * (Half.Y + 53 * MenuRasterScale * Scale)) - Center;
    const bool bDoorOpen = (OpenVehicleActions & 3) != 0;
    const double Side = bDoorOpen ? 188.0 : 111.0;
    const double Front = 142.0;
    const double Rear = 365.0;
    double Fit = 0.0;
    const auto TrySide = [&](double EyeSide, double CenterSide, double Margin, double Edge)
    {
        constexpr double Clearance = 12.0;
        const double Room = EyeSide - Edge - Clearance;
        if (Room > 0.0)
        {
            const double Travel = EyeSide - CenterSide + Margin;
            Fit = FMath::Max(Fit, Room / FMath::Max(Room, Travel));
        }
    };
    const double MarginX = FMath::Abs(Width.X) + FMath::Abs(Height.X);
    const double MarginY = FMath::Abs(Width.Y) + FMath::Abs(Height.Y);
    TrySide(Viewer.X, Center.X, MarginX, Side);
    TrySide(-Viewer.X, -Center.X, MarginX, Side);
    TrySide(Viewer.Y, Center.Y, MarginY, Front);
    TrySide(-Viewer.Y, -Center.Y, MarginY, Rear);
    // While someone physically leans into the envelope, preserve the last usable perspective.
    return Fit > 0.0 ? FMath::Max(0.10, Fit) : 1.0;
}

void UCarSpatialConfigurator::RecallPanels()
{
    const auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
    if (!Pawn->IsLocallyControlled() || !Panels.IsValidIndex(ViewPanelIndex))
    {
        return;
    }
    const UCameraComponent* Camera = Pawn->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FRotator View = Camera->GetComponentRotation();
    const FVector Forward = FRotator(0, View.Yaw, 0).Vector();
    const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
    const FVector Offsets[] = {
        FVector(245, -110, -3), FVector(271, 159, 13), FVector(288, -128, 82), FVector(158, 0, -47),
        FVector(130, -26, 12), FVector(151, 76, 56)
    };
    const bool bSeated = OutsideSeat.IsSet();
    const bool bWheelView = IsAudiWheelView();
    const bool bAudiExterior = UsesAudiExteriorLayout();
    const bool bExploded = ShowsExplodedControls();
    const bool bGuideOpen = IsGuideOpen();
    const bool bDrivingWeather = IsAudiDriving();
    const bool bWelcome = ShouldShowAudiWelcome();
    const TOptional<FTransform> CockpitAnchor = GetAudiCockpitMenuAnchor();
    const FVector SeatEye = CockpitAnchor.IsSet() ? CockpitAnchor->GetLocation() : Eye;
    const FVector SeatForward = CockpitAnchor.IsSet() ? CockpitAnchor->GetUnitAxis(EAxis::X) : Forward;
    const FVector SeatRight = FVector::CrossProduct(FVector::UpVector, SeatForward);
    const double PanelDistanceScale = bSeated ? 0.32 : 1.0;
    for (int32 Index = 0; Index < Panels.Num(); ++Index)
    {
        UWidgetComponent* Window = Panels[Index];
        const bool bCockpitWindow = CockpitAnchor.IsSet() && Index >= 3;
        FVector Offset = Offsets[Index] * PanelDistanceScale;
        double Scale = 0.147 * PanelDistanceScale;
        if (Index >= 4)
        {
            if (Index == 4)
            {
                Offset = bSeated ? FVector(35, -7, 7.3) : FVector(143, -65, 16);
            }
            Scale = bSeated ? 0.018 : 0.098;
            if (bCockpitWindow)
            {
                // Limit the real height of the panel and leave room for its move handle above the dock.
                const double Height = FMath::Max(1.0, static_cast<double>(Window->GetDrawSize().Y) / MenuRasterScale);
                Scale = FMath::Min(0.022, 8.6 / Height);
                Offset = FVector(36, Index == 4 ? -2.8 : 12.5, 3.2 + 0.5 * Height * Scale);
                if (bDrivingWeather && Index == 4)
                {
                    Offset = FVector(39, 13.5, -1.15);
                }
            }
            else if (bSeated && Index == ViewPanelIndex)
            {
                Offset = FVector(36, 12.5, 7.0);
            }
        }
        else if (bSeated && Index == 3)
        {
            // Leave a gap beneath the vehicle window and above the wheel.
            Offset = FVector(46, 4, -4);
            Scale = 0.0415;
            if (bDrivingWeather)
            {
                Offset = FVector(46, 15, -6.5);
                Scale = 0.029;
            }
        }
        if (bAudiExterior)
        {
            // Leave the car silhouette free between the side panels and the lower dock (Dock proud in Z like a visionOS ornament).
            const FVector AudiOffsets[] = {
                FVector(245, -143, 62), FVector(271, 168, 62), FVector(288, -168, 166),
                FVector(153, 0, -75), FVector(146, -76, 55), FVector(156, 75, 53)
            };
            Offset = AudiOffsets[Index];
            if (!bWheelView && Index < 3)
            {
                Offset = AudiOffsets[0];
            }
        }
        if (bWheelView && Index == 0)
        {
            Offset = FVector(150, -82, 28);
            Scale = 0.116;
        }
        else if (bWheelView && Index == 3)
        {
            Offset = FVector(170, 24, 67);
            Scale = 0.126;
        }
        if (bExploded && Index == 4)
        {
            Offset = FVector(165, -119, 41);
            Scale = 0.098;
        }
        if (bGuideOpen && Index == ViewPanelIndex)
        {
            Offset = FVector(166, bExploded ? 96 : 66, bExploded ? 59 : 48);
            Scale = 0.114;
        }
        const FVector AnchorEye = bCockpitWindow ? SeatEye : Eye;
        FVector Position = AnchorEye + (bCockpitWindow ? SeatForward : Forward) * Offset.X +
            (bCockpitWindow ? SeatRight : Right) * Offset.Y + FVector::UpVector * Offset.Z;
        if (!bSeated && Index == 2)
        {
            const double Floor = bMixedReality ? RoomTrackingOrigin.GetLocation().Z : ShowroomTransform.GetLocation().Z - 27.0;
            Position.Z = FMath::Max(Position.Z, Floor + Window->GetDrawSize().Y * Scale / (2.0 * MenuRasterScale) + 10.0);
        }
        if (!PlacedWindows.Contains(Window) && (!WindowDrag || WindowDrag->Handle->GetAttachParent() != Window))
        {
            const FRotator Rotation = (AnchorEye - Position).Rotation();
            const double Fit = bAudiExterior ? FitAudiExteriorWindow(Window, Eye, Position, Rotation, Scale / MenuRasterScale) : 1.0;
            Position = FMath::Lerp(AnchorEye, Position, Fit);
            const double BaseScale = Scale * Fit / MenuRasterScale;
            Window->SetWorldScale3D(FVector(BaseScale));
            Window->SetWorldLocationAndRotation(Position, Rotation);
            SetWindowReadabilityReference(Window, Eye, BaseScale);
        }
        const bool bAudiCabin = bSeated && !IsYu7Comparison();
        const bool bSharedPanel = bAudiCabin ? (bVehiclePanelVisible || bCabinInteriorVisible || bWeatherPanelVisible || bDriveMapPanelVisible)
            : (bVehiclePanelVisible || bWeatherPanelVisible || bDriveMapPanelVisible);
        const bool bOptions = bExteriorOptionsVisible && !bSeated && !bSharedPanel && Index < 3 &&
            (HiddenExteriorOptions & (1 << Index)) == 0 &&
            (bWheelView ? Index == 0 : !bViewPanelVisible && (!bAudiExterior || Index == AudiOptionsPage));
        const bool bContent = (Index == 4 && bSharedPanel) || (Index == ViewPanelIndex && bViewPanelVisible) || bOptions;
        const bool bVisible = bWorldPanelsRequested && (!bDrivingWeather || Index == 3 || (Index == 4 && bWeatherPanelVisible)) &&
            ((Index == 3 && !bWelcome) || (bGuideOpen && Index == ViewPanelIndex) ||
                ((bExploded && Index == 4) || (!bGuideOpen && !bCabinPanelsCollapsed && bContent)));
        const bool bWasVisible = Window->IsVisible();
        Window->SetVisibility(bVisible);
        Window->SetCollisionEnabled(bVisible ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
        FPanelMotion& Motion = PanelMotion.FindOrAdd(Window);
        if (bVisible)
        {
            if (Motion.TargetScale <= 0.0 || !PlacedWindows.Contains(Window))
            {
                Motion.TargetScale = Window->GetComponentScale().X;
            }
            if (!bWasVisible)
            {
                Motion.OpenAlpha = 0.02f;
                Motion.OpenVelocity = 0.0f;
                Motion.LastAppliedAlpha = 0.02f;
                Window->SetTintColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.02f));
            }
        }
        else
        {
            Motion.OpenAlpha = 0.0f;
            Motion.OpenVelocity = 0.0f;
            Motion.HoverStrength = 0.0f;
            Motion.PinchPulse = 0.0f;
        }
        Motion.bWasVisible = bVisible;
    }
    bPanelsReady = true;
}

void UCarSpatialConfigurator::SetWindowReadabilityReference(UWidgetComponent* Window, const FVector& Eye, double BaseScale)
{
    const double Distance = FVector::Dist(Eye, Window->GetComponentLocation());
    WindowReadability.Add(Window, {BaseScale, FMath::Max(1.0, Distance)});
    PanelMotion.FindOrAdd(Window).TargetScale = BaseScale;
}

void UCarSpatialConfigurator::UpdateWindowReadability(const FVector& Eye)
{
    const auto* GrabbedWindow = WindowDrag ? WindowDrag->Handle->GetAttachParent() : nullptr;
    const bool bCockpitLayout = OutsideSeat.IsSet() && !IsYu7Comparison();
    for (const auto& Entry : WindowReadability)
    {
        UWidgetComponent* Window = Entry.Key.Get();
        if (!Window || !Window->IsVisible() ||
            (!Panels.Contains(Window) && !PlacedWindows.Contains(Window) && Window != GrabbedWindow) ||
            (Window == Yu7DriveDisplay && Drive && !Drive->IsParked()))
        {
            continue;
        }
        if (bCockpitLayout && (Window == Panels[3] || Window == Panels[4] || Window == Panels[ViewPanelIndex]) &&
            Window != GrabbedWindow && !PlacedWindows.Contains(Window))
        {
            continue;
        }
        if (Window == GrabbedWindow && UsesAudiExteriorLayout() && (Panels.Contains(Window) || Window == HandMenuEntry))
        {
            continue;
        }

        // Preserve the minimum apparent text size without making distant windows unbounded.
        const double Distance = FVector::Dist(Eye, Window->GetComponentLocation());
        const auto& Reference = Entry.Value;
        const double Scale = Reference.BaseScale * FMath::Clamp(Distance / Reference.ReferenceDistance, 1.0, 3.25);
        FPanelMotion& Motion = PanelMotion.FindOrAdd(Window);
        Motion.TargetScale = Scale;
        const double EffectiveScale = Scale * (Motion.OpenAlpha >= 0.995f ? 1.0 : FMath::Lerp(0.945, 1.0, static_cast<double>(Motion.OpenAlpha)));
        if (!FMath::IsNearlyEqual(Window->GetComponentScale().X, EffectiveScale, Reference.BaseScale * 0.008))
        {
            Window->SetWorldScale3D(FVector(EffectiveScale));
        }
    }
}

void UCarSpatialConfigurator::RecallPanelMenu()
{
    bWorldPanelsRequested = true;
    if (bCabinPanelsCollapsed && !OutsideSeat.IsSet())
    {
        bCabinPanelsCollapsed = false;
        bVehiclePanelVisible = true;
        bRefreshPanels = true;
    }
    RecallPanels();
}

void UCarSpatialConfigurator::RecallWindowLayout()
{
    ResetWindowPositions();
    RecallPanelMenu();
}

void UCarSpatialConfigurator::ToggleWorldPanels()
{
    if (bWorldPanelsRequested)
    {
        CloseGuide();
        SetDockToolsOpen(false);
        bWorldPanelsRequested = false;
        RecallPanels();
    }
    else
    {
        RecallPanelMenu();
    }
    bWristRefresh = true;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial floating menu open=%d"), bWorldPanelsRequested);
}

void UCarSpatialConfigurator::RefreshPanels()
{
    const auto FitPanel = [this](int32 Index, int32 Width, int32 MinimumHeight, const TSharedRef<SWidget>& Widget)
    {
        Widget->SlatePrepass(1.0f);
        const int32 Height = FMath::Max(MinimumHeight, FMath::CeilToInt(Widget->GetDesiredSize().Y) + 8);
        Panels[Index]->SetDrawSize(FVector2D(Width, Height) * MenuRasterScale);
        SetMenuWidget(Panels[Index], Widget);
    };
    const bool bWheelView = IsAudiWheelView();
    FitPanel(0, bWheelView ? 402 : 546, bWheelView ? 218 : 448,
        bWheelView ? BuildOptions(WheelOptionGroup, WheelOptionGroup + 1, 0, LOCTEXT("WheelPicker", "更换轮毂")) :
        BuildOptions(0, 2, 0, LOCTEXT("Exterior", "外观")));
    FitPanel(1, 534, 620, BuildOptions(2, Current.Options.Num(), 1, LOCTEXT("Interior", "内饰")));
    FitPanel(2, 456, 380, BuildPresets());
    const FVector2D PreviousControlsSize = Panels[3]->GetDrawSize();
    const bool bCockpitLayout = OutsideSeat.IsSet() && !IsYu7Comparison();
    const int32 ControlsHeight = bDriverSeated && bYu7Ready ? 270 : (bDriverSeated || bMixedReality ? 220 : 149);
    if (bCockpitLayout)
    {
        FitPanel(3, IsAudiDriving() ? 165 : 800, 0, BuildAudiCockpitControls());
    }
    else
    {
        FitPanel(3, 960, ControlsHeight, BuildControls());
    }
    const bool bShowWeather = bWeatherPanelVisible && Weather.IsValid();
    const int32 SharedPanelHeight = bCockpitLayout ? 0 : (bDriveMapPanelVisible ? 430 : (bShowWeather ? 535 : 0));
    const FVector2D PreviousSharedSize = Panels[4]->GetDrawSize();
    FitPanel(4, 750, SharedPanelHeight, ShowsExplodedControls() ? BuildExplodedPanel() : bShowWeather ? BuildWeatherPanel() : bDriveMapPanelVisible ? BuildDriveMapPanel() : bCockpitLayout
        ? (bCabinInteriorVisible ? BuildOptions(2, Current.Options.Num(), 4, LOCTEXT("Interior", "内饰")) : BuildAudiCabinPanel())
        : BuildVehiclePanel());
    UWidgetComponent* ViewsPanel = Panels[ViewPanelIndex];
    const FVector2D PreviousViewSize = ViewsPanel->GetDrawSize();
    if (IsGuideOpen())
    {
        FitPanel(ViewPanelIndex, IsExplodedViewOpen() ? 610 : 748, 0, BuildGuidePanel());
    }
    else if (bViewPanelVisible)
    {
        FitPanel(ViewPanelIndex, 680, 0, BuildViewPanel());
    }
    if ((Panels[3]->IsVisible() && Panels[3]->GetDrawSize() != PreviousControlsSize) ||
        (Panels[4]->IsVisible() && Panels[4]->GetDrawSize() != PreviousSharedSize) ||
        (ViewsPanel->IsVisible() && ViewsPanel->GetDrawSize() != PreviousViewSize))
    {
        RecallPanels();
    }
}

UTexture2D* UCarSpatialConfigurator::GetGalleryTexture(FName Name)
{
    if (Name.IsNone())
    {
        return nullptr;
    }
    if (const auto* Cached = GalleryTextures.Find(Name))
    {
        return Cached->Get();
    }
    const FString Key = Name.ToString();
    UTexture2D* Texture = nullptr;
    if (Key.StartsWith(TEXT("/Game/")))
    {
        Texture = LoadObject<UTexture2D>(nullptr, *Key);
    }
    else
    {
        const bool bGlyph = Key.StartsWith(TEXT("Glyph"));
        Texture = FImageUtils::ImportFileAsTexture2D(FPaths::ProjectContentDir() / TEXT("CarConfigurator/SpatialGallery") /
            (Key + (bGlyph ? TEXT(".png") : TEXT(".jpg"))));
        UE_LOG(LogTemp, Display, TEXT("CarSpatial gallery %s=%s loaded=%d"), bGlyph ? TEXT("glyph") : TEXT("photo"), *Key, Texture != nullptr);
    }
    GalleryTextures.Add(Name, Texture);
    return Texture;
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildOptions(int32 FirstGroup, int32 LastGroup, int32 PanelIndex, const FText& Title)
{
    auto Content = SNew(SVerticalBox);
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
    [
        GalleryHeader(Title, GetGalleryTexture(TEXT("GlyphClose")),
            FOnClicked::CreateWeakLambda(this, [this, PanelIndex]
            {
                if (PanelIndex == 4)
                {
                    bCabinInteriorVisible = false;
                    bRefreshPanels = true;
                    RecallPanels();
                }
                else
                {
                    HiddenExteriorOptions |= 1 << PanelIndex;
                    RecallPanels();
                }
                return FReply::Handled();
            }),
            PanelIndex == 4 ? LOCTEXT("CabinInteriorSub", "定制座舱饰条、皮革与座椅")
                : LOCTEXT("ShowroomOptionsSub", "实时预览个性化定制方案"))
    ];
    if (PanelIndex < 3 && UsesAudiExteriorLayout() && !IsAudiWheelView())
    {
        Content->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[BuildAudiOptionTabs()];
    }
    for (int32 Group = FirstGroup; Group < LastGroup; ++Group)
    {
        UVariantSet* Set = Variants->GetVariantSet(Group);
        if (!Set)
        {
            continue;
        }
        const FName Icon = Group < UE_ARRAY_COUNT(OptionIcons) ? OptionIcons[Group] : NAME_None;
        const auto Selection = SNew(STextBlock).Font(ShowroomFont(19))
            .ColorAndOpacity(CarSpatialStyle::GalleryAccent)
            .Text_Lambda([this, Set, Group]
            {
                const UVariant* Selected = Set->GetVariant(Current.Options[Group]);
                return Selected ? VariantName(Selected, Current.Options[Group]) : FText::GetEmpty();
            });
        if (PanelIndex == 4)
        {
            const auto Row = SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
                [
                    SNew(SBox).WidthOverride(192)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()[Label(GroupName(Group), 26, TextColor, true)]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)[Selection]
                    ]
                ];
            for (int32 Index = 0; Index < Set->GetNumVariants(); ++Index)
            {
                Row->AddSlot().AutoWidth().Padding(0, 0, 7, 0)
                [BuildOption(Group, Index, Set->GetVariant(Index), FVector2D(103, 59))];
            }
            Content->AddSlot().AutoHeight().Padding(0, 5, 0, 3)[Row];
            continue;
        }
        Content->AddSlot().AutoHeight().Padding(0, 12, 0, 7)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
            [SNew(SBox).WidthOverride(24).HeightOverride(24)[Thumbnail(GetGalleryTexture(Icon), FVector2D(24, 24))]]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [Label(GroupName(Group), 23, TextColor, true)]
        ];
        constexpr int32 PerRow = 5;
        for (int32 First = 0; First < Set->GetNumVariants(); First += PerRow)
        {
            auto Row = SNew(SHorizontalBox);
            for (int32 Index = First; Index < FMath::Min(First + PerRow, Set->GetNumVariants()); ++Index)
            {
                const FVector2D Size = Group == 0 ? FVector2D(84, 68) : FVector2D(105, 76);
                Row->AddSlot().AutoWidth().Padding(0, 0, 6, 6)[BuildOption(Group, Index, Set->GetVariant(Index), Size)];
            }
            Content->AddSlot().AutoHeight()[Row];
        }
        Content->AddSlot().AutoHeight().Padding(0, 1, 0, 4)
        [Selection];
    }
    if (PanelIndex == 4)
    {
        Content->AddSlot().AutoHeight().Padding(0, 8, 0, 0)
        [
            Button(LOCTEXT("AudiSeatAdjust", "调节座椅位置"), FOnClicked::CreateWeakLambda(this, [this]
            {
                RunVehicleAction(SeatActionIndex);
                return FReply::Handled();
            }), 24, false, 10, GetGalleryTexture(TEXT("GlyphSeat")))
        ];
    }
    return Frame(Content);
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildOption(int32 Group, int32 Index, UVariant* Variant, FVector2D Size)
{
    return SNew(SBox).WidthOverride(Size.X + 8).HeightOverride(Size.Y + 8)
    [
        SNew(SSpatialGlassButton)
        .ButtonStyle(&CarSpatialStyle::GalleryButton())
        .ContentPadding(FMargin(0))
        .CornerRadius(16.0f)
        .HoverScale(1.045f)
        .ToolTip(VariantName(Variant, Index))
        .MetaData(MakeShared<FCockpitHintMetadata>(VariantName(Variant, Index)))
        .OnClicked(FOnClicked::CreateWeakLambda(this, [this, Group, Index]
        {
            Select(Group, Index);
            return FReply::Handled();
        }))
        [
            SNew(SBorder)
            .BorderImage_Lambda([this, Group, Index]
            {
                return Current.Options[Group] == Index ? &CarSpatialStyle::GallerySelected : &CarSpatialStyle::Clear;
            })
            .Padding(4)
            [RoundedThumbnail(Variant->GetThumbnail(), Size, 12.0f)]
        ]
    ];
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildPresets()
{
    auto Content = SNew(SVerticalBox);
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
    [
        GalleryHeader(LOCTEXT("Saved", "已存方案"), GetGalleryTexture(TEXT("GlyphClose")),
            FOnClicked::CreateWeakLambda(this, [this]
            {
                HiddenExteriorOptions |= 1 << 2;
                RecallPanels();
                return FReply::Handled();
            }),
            LOCTEXT("SavedPresetsSub", "保存或恢复整车定制组合"))
    ];
    if (UsesAudiExteriorLayout() && !IsAudiWheelView())
    {
        Content->AddSlot().AutoHeight().Padding(0, 0, 0, 10)[BuildAudiOptionTabs()];
    }
    if (Saved->Presets.IsEmpty())
    {
        Content->AddSlot().AutoHeight().Padding(2, 4, 2, 14)
        [RegularLabel(LOCTEXT("Empty", "保存当前配置以便下次一键切换。"), 18, CarSpatialStyle::GallerySubtle)];
    }
    for (int32 Index = 0; Index < Saved->Presets.Num(); ++Index)
    {
        const auto& Options = Saved->Presets[Index].Options;
        const int32 PaintIndex = Options.IsEmpty() ? INDEX_NONE : Options[0];
        UVariant* Paint = Variants->GetVariantSet(0)->GetVariant(PaintIndex);
        auto Samples = SNew(SHorizontalBox);
        for (int32 Group : {0, 1, 2})
        {
            if (Options.IsValidIndex(Group))
            {
                if (UVariant* Variant = Variants->GetVariantSet(Group)->GetVariant(Options[Group]))
                {
                    Samples->AddSlot().AutoWidth().Padding(0, 0, 5, 0)
                    [SNew(SBox).WidthOverride(48).HeightOverride(42)[RoundedThumbnail(Variant->GetThumbnail(), FVector2D(48, 42), 9.0f)]];
                }
            }
        }
        Content->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(SSpatialGlassButton)
            .ButtonStyle(&CarSpatialStyle::GalleryButton())
            .ContentPadding(FMargin(10, 8))
            .CornerRadius(18.0f)
            .HoverScale(1.028f)
            .HAlign(HAlign_Fill)
            .OnClicked(FOnClicked::CreateWeakLambda(this, [this, Index]
            {
                RestorePreset(Index);
                return FReply::Handled();
            }))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()[Samples]
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(12, 0)
                [Label(Paint ? VariantName(Paint, PaintIndex) : LOCTEXT("SavedBuild", "已存方案"), 19)]
            ]
        ];
    }
    Content->AddSlot().AutoHeight().Padding(0, 6, 0, 0)
    [
        Button(LOCTEXT("Save", "保存当前方案"), FOnClicked::CreateWeakLambda(this, [this]
        {
            SavePreset();
            return FReply::Handled();
        }), 20, true, 12, nullptr, true)
    ];
    return Frame(Content);
}

void UCarSpatialConfigurator::SetDockToolsOpen(bool bOpen)
{
    if (bDockToolsOpen == bOpen && (bOpen || DriveConfirmation == EDriveConfirmation::None)) { return; }
    bDockToolsOpen = bOpen;
    if (!bOpen) { DriveConfirmation = EDriveConfirmation::None; }
    bRefreshPanels = true;
    bPanelsReady = false;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial dock tools open=%d"), bOpen);
}

void UCarSpatialConfigurator::RequestDriveConfirmation(bool bEndDrive)
{
    DriveConfirmation = bEndDrive ? EDriveConfirmation::End : EDriveConfirmation::Restart;
    bRefreshPanels = true;
    bPanelsReady = false;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial drive confirmation open end=%d"), bEndDrive);
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildDriveConfirmation()
{
    const bool bEnd = DriveConfirmation == EDriveConfirmation::End;
    return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryWindow).Padding(FMargin(22, 16))
    [SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
        [Label(bEnd ? LOCTEXT("ConfirmDriveEndTitle", "结束试驾？") : LOCTEXT("ConfirmDriveRestartTitle", "重开试驾？"), 24, TextColor, true)]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
        [RegularLabel(LOCTEXT("ConfirmDriveResetDetail", "车辆将回到起点，当前行程会清零。"), 18, CarSpatialStyle::GallerySubtle)]
        + SVerticalBox::Slot().AutoHeight()
        [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
            [Button(LOCTEXT("CancelDriveReset", "取消"), FOnClicked::CreateWeakLambda(this, [this]
            {
                DriveConfirmation = EDriveConfirmation::None;
                bRefreshPanels = true;
                bPanelsReady = false;
                UE_LOG(LogTemp, Display, TEXT("CarSpatial drive confirmation cancelled"));
                return FReply::Handled();
            }), 20, false, 10)]
            + SHorizontalBox::Slot().FillWidth(1)
            [Button(bEnd ? LOCTEXT("ConfirmDriveEnd", "结束试驾") : LOCTEXT("ConfirmDriveRestart", "确认重开"),
                FOnClicked::CreateWeakLambda(this, [this, bEnd]
                {
                    SetDockToolsOpen(false);
                    UE_LOG(LogTemp, Display, TEXT("CarSpatial drive confirmation accepted end=%d"), bEnd);
                    bEnd ? EndDrive() : RestartDriveAtStart();
                    return FReply::Handled();
                }), 20, true, 10, nullptr, true)]]];
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildAudiGearSelector()
{
    const ECarDriveMode CurrentMode = Drive ? Drive->GetDriveMode() : ECarDriveMode::Standard;
    const bool bSportMode = CurrentMode == ECarDriveMode::Sport;
    struct FGearItem
    {
        ECarDriveGear Gear;
        const TCHAR* Code;
        FText SubLabel;
        FText Hint;
    };
    const FGearItem Items[] = {
        {ECarDriveGear::Park, TEXT("P"), LOCTEXT("GearSubP", "驻车"), LOCTEXT("GearHintP", "P 驻车 · 轻捏直选")},
        {ECarDriveGear::Reverse, TEXT("R"), LOCTEXT("GearSubR", "倒车"), LOCTEXT("GearHintR", "R 倒车 · 轻捏直选")},
        {ECarDriveGear::Neutral, TEXT("N"), LOCTEXT("GearSubN", "空挡"), LOCTEXT("GearHintN", "N 空挡 · 轻捏直选")},
        {ECarDriveGear::Drive, bSportMode ? TEXT("S") : TEXT("D"),
            bSportMode ? LOCTEXT("GearSubS", "运动") : LOCTEXT("GearSubD", "前进"),
            bSportMode ? LOCTEXT("GearHintS", "S 运动前进 · 轻捏直选") : LOCTEXT("GearHintD", "D 前进 · 轻捏直选")},
    };
    const bool bEngine = IsEngineOn();
    const ECarDriveGear CurrentGear = Drive ? Drive->GetGear() : ECarDriveGear::Park;
    const bool bGrabNear = Drive && (Drive->IsHoldingSelector() || Drive->IsHandNearSelector());
    auto GearRow = SNew(SHorizontalBox);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Items); ++Index)
    {
        const FGearItem& Item = Items[Index];
        const bool bActive = CurrentGear == Item.Gear;
        const FLinearColor CodeColor = bActive ? CarSpatialStyle::ObsidianInk : TextColor;
        const FLinearColor SubColor = bActive ? FLinearColor(0.14f, 0.17f, 0.22f, 0.85f) : Muted;
        GearRow->AddSlot().FillWidth(1).Padding(Index == 0 ? 0 : 4, 0, Index == 3 ? 0 : 4, 0)
        [
            SNew(SSpatialGlassButton)
            .ButtonStyle(bActive ? &CarSpatialStyle::PrimaryPillButton() : &CarSpatialStyle::GalleryButton(false))
            .ContentPadding(FMargin(6, 7))
            .CornerRadius(15.0f)
            .HoverScale(1.042f)
            .bLightActive(bActive)
            .MetaData(MakeShared<FCockpitHintMetadata>(Item.Hint))
            .OnClicked(FOnClicked::CreateWeakLambda(this, [this, Gear = Item.Gear]
            {
                if (!Drive || Drive->IsElectric())
                {
                    return FReply::Handled();
                }
                if (Gear == ECarDriveGear::Park && !Drive->IsParked() && Drive->GetSpeedExactKph() > 0.5f)
                {
                    Drive->RequestPark();
                    Status = LOCTEXT("GearStoppingToPark", "正在减速并挂入 P 挡");
                    bRefreshPanels = true;
                }
                else
                {
                    SelectDriveGear(Gear);
                }
                UpdateAudiGearSelector();
                return FReply::Handled();
            }))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                [Label(FText::FromString(Item.Code), 22, CodeColor, true)]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 1, 0, 0)
                [RegularLabel(Item.SubLabel, 11, SubColor)]
            ]
        ];
    }

    struct FModeItem
    {
        ECarDriveMode Mode;
        FText Title;
        FText Hint;
    };
    const FModeItem Modes[] = {
        {ECarDriveMode::Comfort, LOCTEXT("DriveModeComfortBtn", "舒适 70"), LOCTEXT("DriveModeComfortHint", "舒适模式 · 最高 70 km/h")},
        {ECarDriveMode::Standard, LOCTEXT("DriveModeStandardBtn", "标准 90"), LOCTEXT("DriveModeStandardHint", "标准模式 · 最高 90 km/h")},
        {ECarDriveMode::Sport, LOCTEXT("DriveModeSportBtn", "运动 110"), LOCTEXT("DriveModeSportHint", "运动模式 · 最高 110 km/h")},
    };
    auto ModeRow = SNew(SHorizontalBox);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Modes); ++Index)
    {
        const FModeItem& Item = Modes[Index];
        const bool bSelected = CurrentMode == Item.Mode;
        ModeRow->AddSlot().FillWidth(1).Padding(Index == 0 ? 0 : 4, 0, Index == 2 ? 0 : 4, 0)
        [
            SNew(SSpatialGlassButton)
            .ButtonStyle(&CarSpatialStyle::GalleryButton(bSelected))
            .ContentPadding(FMargin(6, 5))
            .CornerRadius(12.0f)
            .HoverScale(1.032f)
            .bLightActive(false)
            .MetaData(MakeShared<FCockpitHintMetadata>(Item.Hint))
            .OnClicked(FOnClicked::CreateWeakLambda(this, [this, Mode = Item.Mode]
            {
                if (!Drive || Drive->IsElectric())
                {
                    return FReply::Handled();
                }
                Drive->SetDriveMode(Mode);
                PlayGearShiftAudio();
                Status = FText::Format(LOCTEXT("DriveModeChanged", "已切换至{0}模式 · 最高 {1} km/h"),
                    Drive->GetDriveModeLabel(), FText::AsNumber(Drive->GetDriveModeTopSpeedKph()));
                UpdateAudiGearSelector();
                return FReply::Handled();
            }))
            [
                SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
                [Label(Item.Title, 13, bSelected ? CarSpatialStyle::GalleryAccent : Muted, bSelected)]
            ]
        ];
    }

    const FText Caption = !bEngine
        ? LOCTEXT("GearSelectorNeedIgnition", "请先点击点火键 · 看向 P/R/N/D 轻捏挂挡")
        : (bGrabNear
            ? LOCTEXT("GearSelectorGrabReady", "手已就位 · 推拉挡杆或轻捏直选")
            : LOCTEXT("GearSelectorGazeReady", "轻捏直选挡位与模式 · 或手抓下方挡杆"));
    return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryWindow).Padding(FMargin(10, 8))
    [
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[GearRow]
        + SVerticalBox::Slot().AutoHeight().Padding(6, 6)[HairlineDivider(false, 1.0f)]
        + SVerticalBox::Slot().AutoHeight()[ModeRow]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 5, 0, 0)
        [RegularLabel(Caption, 12, bGrabNear ? CarSpatialStyle::GalleryAccent : Muted)]
    ];
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildDriveEventCard()
{
    if (ActiveDriveEventCard == EDriveEventCard::Crash)
    {
        const bool bSevere = Drive && Drive->IsLastCrashSevere();
        const FText Title = bSevere
            ? LOCTEXT("CrashCardTitleSevere", "碰撞保护已触发 · 安全气囊已弹出")
            : LOCTEXT("CrashCardTitleLight", "轻微碰撞提示");
        const FText Body = bSevere
            ? LOCTEXT("CrashCardBodySevere", "与对向来车发生碰撞 · 前风挡受损，已紧急制动并开启双闪")
            : LOCTEXT("CrashCardBodyLight", "与对向来车发生低速剐蹭 · 车辆已自动制动并开启双闪");
        return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryWindow).Padding(FMargin(24, 20))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 6)
            [Label(Title, 25, bSevere ? FLinearColor(1.0f, 0.36f, 0.24f) : FLinearColor(1.0f, 0.66f, 0.26f), true)]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 18)
            [RegularLabel(Body, 17, TextColor)]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 10, 0)
                [Button(LOCTEXT("CrashRecoverLane", "一键回正继续开"), FOnClicked::CreateWeakLambda(this, [this]
                {
                    RecoverFromTrafficCrash();
                    return FReply::Handled();
                }), 20, true, 12, nullptr, true)]
                + SHorizontalBox::Slot().FillWidth(1)
                [Button(LOCTEXT("CrashRestartStart", "返回起点重开"), FOnClicked::CreateWeakLambda(this, [this]
                {
                    HideDriveEventCard();
                    if (Cabin)
                    {
                        Cabin->SetHazardLights(false);
                        Cabin->ClearCrashEffects();
                    }
                    RestartDriveAtStart();
                    return FReply::Handled();
                }), 20, false, 12)]
            ]
        ];
    }

    const auto* Maps = GetWorld()->GetSubsystem<UCarDriveMap>();
    const FText RouteName = Maps ? UCarDriveMap::GetName(Maps->GetSelected()) : LOCTEXT("RouteFallback", "试驾路线");
    const float TripKm = Drive ? Drive->GetTripKm() : 0.0f;
    const int32 TotalSeconds = Drive ? FMath::Max(1, FMath::RoundToInt(Drive->GetDriveDurationSeconds())) : 0;
    const int32 PeakKph = Drive ? Drive->GetPeakSpeedKph() : 0;
    const int32 Collisions = Drive ? Drive->GetCollisionCount() : 0;
    FNumberFormattingOptions KmFormat;
    KmFormat.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
    const FText DurationText = FText::FromString(FString::Printf(TEXT("%02d:%02d"), TotalSeconds / 60, TotalSeconds % 60));
    const FText SafetyText = Collisions == 0
        ? LOCTEXT("ArrivalSafeZero", "零碰撞安全抵达")
        : FText::Format(LOCTEXT("ArrivalSafeCount", "触发碰撞保护 {0} 次"), FText::AsNumber(Collisions));
    const auto StatChip = [](const FText& Name, const FText& Value, FLinearColor Accent)
    {
        return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryTile).Padding(FMargin(10, 8))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[RegularLabel(Name, 13, Muted)]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 3, 0, 0)[Label(Value, 19, Accent, true)]
        ];
    };
    return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryWindow).Padding(FMargin(24, 20))
    [
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 4)
        [Label(LOCTEXT("ArrivalCardTitle", "试驾完成 · 已抵达终点站"), 26, TextColor, true)]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 14)
        [RegularLabel(FText::Format(LOCTEXT("ArrivalRouteSubtitle", "{0}  ·  {1}"), RouteName, SafetyText),
            16, Collisions == 0 ? FLinearColor(0.46f, 0.90f, 0.64f) : FLinearColor(1.0f, 0.68f, 0.34f))]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 6, 0)
            [StatChip(LOCTEXT("StatDistance", "行驶里程"),
                FText::Format(LOCTEXT("StatKmValue", "{0} km"), FText::AsNumber(TripKm, &KmFormat)), TextColor)]
            + SHorizontalBox::Slot().FillWidth(1).Padding(3, 0)
            [StatChip(LOCTEXT("StatDuration", "试驾用时"), DurationText, TextColor)]
            + SHorizontalBox::Slot().FillWidth(1).Padding(6, 0, 0, 0)
            [StatChip(LOCTEXT("StatPeakSpeed", "最高时速"),
                FText::Format(LOCTEXT("StatKphValue", "{0} km/h"), FText::AsNumber(PeakKph)), TextColor)]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
            [Button(LOCTEXT("ArrivalExitCar", "下车赏车"), FOnClicked::CreateWeakLambda(this, [this]
            {
                bArrivalCardDismissed = true;
                HideDriveEventCard();
                ExitSeat();
                bWorldPanelsRequested = false;
                RecallPanels();
                Status = LOCTEXT("ArrivalAdmiring", "已抵达终点站 · 可环车欣赏风景");
                return FReply::Handled();
            }), 19, true, 11, nullptr, true)]
            + SHorizontalBox::Slot().FillWidth(1)
            [Button(LOCTEXT("ArrivalSwitchRoute", "换条路线"), FOnClicked::CreateWeakLambda(this, [this]
            {
                OpenRouteSwitchFromArrival();
                return FReply::Handled();
            }), 19, false, 11)]
        ]
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
            [Button(LOCTEXT("ArrivalRestart", "重新试驾"), FOnClicked::CreateWeakLambda(this, [this]
            {
                bArrivalCardDismissed = true;
                HideDriveEventCard();
                RestartDriveAtStart();
                return FReply::Handled();
            }), 19, false, 11)]
            + SHorizontalBox::Slot().FillWidth(1)
            [Button(LOCTEXT("ArrivalShowroom", "返回展厅"), FOnClicked::CreateWeakLambda(this, [this]
            {
                bArrivalCardDismissed = true;
                HideDriveEventCard();
                SelectDriveMap(ECarDriveMap::Showroom);
                return FReply::Handled();
            }), 19, false, 11)]
        ]
    ];
}

void UCarSpatialConfigurator::UpdateAudiGearSelector()
{
    if (!AudiGearSelector)
    {
        return;
    }
    const bool bVisible = bDriverSeated && Drive && !Drive->IsElectric() && !bMixedReality &&
        ActiveDriveEventCard != EDriveEventCard::Crash;
    const bool bWasVisible = AudiGearSelector->IsVisible();
    if (bWasVisible != bVisible)
    {
        AudiGearSelector->SetVisibility(bVisible);
        AudiGearSelector->SetCollisionEnabled(bVisible ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
        if (bVisible)
        {
            FPanelMotion& Motion = PanelMotion.FindOrAdd(AudiGearSelector);
            Motion.TargetScale = 0.038 / MenuRasterScale;
            Motion.OpenAlpha = 0.02f;
            Motion.OpenVelocity = 0.0f;
            Motion.bWasVisible = true;
        }
    }
    if (!bVisible)
    {
        return;
    }
    const int32 GearIdx = static_cast<int32>(Drive->GetGear());
    const int32 ModeIdx = static_cast<int32>(Drive->GetDriveMode());
    const bool bEngine = IsEngineOn();
    const bool bGrabNear = Drive->IsHoldingSelector() || Drive->IsHandNearSelector();
    if (!bWasVisible || GearIdx != GearSelectorDisplayedGear || ModeIdx != GearSelectorDisplayedMode ||
        bEngine != bGearSelectorDisplayedEngine || bGrabNear != bGearSelectorDisplayedGrab)
    {
        GearSelectorDisplayedGear = GearIdx;
        GearSelectorDisplayedMode = ModeIdx;
        bGearSelectorDisplayedEngine = bEngine;
        bGearSelectorDisplayedGrab = bGrabNear;
        SetMenuWidget(AudiGearSelector, BuildAudiGearSelector());
        AudiGearSelector->RequestRedraw();
    }
}

void UCarSpatialConfigurator::ShowDriveEventCard(uint8 Kind)
{
    const EDriveEventCard Next = static_cast<EDriveEventCard>(Kind);
    if (!DriveEventCard || Next == EDriveEventCard::None)
    {
        return;
    }
    if (ActiveDriveEventCard == Next && DriveEventCard->IsVisible())
    {
        return;
    }
    ActiveDriveEventCard = Next;
    const TSharedRef<SWidget> Content = BuildDriveEventCard();
    Content->SlatePrepass(1.0f);
    const int32 Width = Next == EDriveEventCard::Crash ? 540 : 560;
    const int32 Height = FMath::Max(170, FMath::CeilToInt(Content->GetDesiredSize().Y) + 12);
    DriveEventCard->SetDrawSize(FVector2D(Width, Height) * MenuRasterScale);
    SetMenuWidget(DriveEventCard, Content);
    const double CardScale = FMath::Min(0.034, 11.2 / static_cast<double>(Height));
    const FVector DriverEyeLocal = ShowroomTransform.InverseTransformPosition(Views[DriverViewIndex].Position);
    const FVector CardPosLocal = ShowroomTransform.InverseTransformPosition(FVector(36.0, -88.0, 110.5));
    DriveEventCard->SetRelativeLocationAndRotation(CardPosLocal, (DriverEyeLocal - CardPosLocal).Rotation());
    DriveEventCard->SetRelativeScale3D(FVector(CardScale / MenuRasterScale));
    DriveEventCard->SetVisibility(true);
    DriveEventCard->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    DriveEventCard->RequestRedraw();
    FPanelMotion& Motion = PanelMotion.FindOrAdd(DriveEventCard);
    Motion.TargetScale = CardScale / MenuRasterScale;
    Motion.OpenAlpha = 0.02f;
    Motion.OpenVelocity = 0.0f;
    Motion.LastAppliedAlpha = 0.02f;
    Motion.bWasVisible = true;
    DriveEventCard->SetTintColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.02f));
    bWorldPanelsRequested = false;
    RecallPanels();
    UpdateAudiGearSelector();
    UE_LOG(LogTemp, Display, TEXT("CarSpatial drive event card shown kind=%d"), Kind);
}

void UCarSpatialConfigurator::HideDriveEventCard()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(CrashCardDelayTimer);
    }
    ActiveDriveEventCard = EDriveEventCard::None;
    if (DriveEventCard)
    {
        DriveEventCard->SetVisibility(false);
        DriveEventCard->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
    UpdateAudiGearSelector();
}

void UCarSpatialConfigurator::UpdateDriveEventCard()
{
    if (!DriveEventCard)
    {
        return;
    }
    const bool bCanShow = bDriverSeated && Drive && !Drive->IsElectric() && !bMixedReality;
    if (!bCanShow && ActiveDriveEventCard != EDriveEventCard::None)
    {
        HideDriveEventCard();
    }
}

void UCarSpatialConfigurator::PlayCrashAudio(bool bSevere)
{
    if (bMuted || !Vehicle || !Vehicle->GetRootComponent())
    {
        return;
    }
    USceneComponent* Root = Vehicle->GetRootComponent();
    if (USoundBase* Thud = LoadObject<USoundBase>(nullptr,
        TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Door_Driver_Ext_Close_01_Cue.Door_Driver_Ext_Close_01_Cue")))
    {
        UGameplayStatics::SpawnSoundAttached(Thud, Root, NAME_None, FVector(-120.0, 0.0, 62.0),
            EAttachLocation::KeepRelativeOffset, true, bSevere ? 1.05f : 0.85f, bSevere ? 0.56f : 0.74f);
    }
    if (!bSevere)
    {
        return;
    }
    if (USoundBase* Impact = LoadObject<USoundBase>(nullptr,
        TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Trunk_Close_01_Cue.Veh_Car_Audi_A5_2013_Trunk_Close_01_Cue")))
    {
        UGameplayStatics::SpawnSoundAttached(Impact, Root, NAME_None, FVector(-180.0, 0.0, 58.0),
            EAttachLocation::KeepRelativeOffset, true, 1.25f, 0.45f);
    }
    // Synthesize crisp airbag deployment pop + inflation hiss + laminated glass crackle (works identically on Win64 and PICO Android).
    constexpr int32 SampleRate = 22050;
    constexpr int32 NumSamples = static_cast<int32>(SampleRate * 0.48f);
    TArray<int16> Pcm;
    Pcm.SetNumZeroed(NumSamples);
    FRandomStream Rand(24011);
    float PrevNoise = 0.0f;
    for (int32 I = 0; I < NumSamples; ++I)
    {
        const float T = static_cast<float>(I) / SampleRate;
        const float White = Rand.FRandRange(-1.0f, 1.0f);
        PrevNoise = FMath::Lerp(PrevNoise, White, 0.35f);
        // 1. Punchy airbag pyrotechnic pop (0 -> 0.06s)
        const float PopEnv = FMath::Exp(-T * 52.0f);
        const float Pop = (FMath::Sin(UE_TWO_PI * (95.0f - T * 400.0f) * T) * 0.75f + PrevNoise * 0.55f) * PopEnv;
        // 2. Gas inflation hiss (0.02s -> 0.24s)
        const float HissEnv = T > 0.015f ? FMath::Exp(-(T - 0.015f) * 11.0f) * FMath::Min(1.0f, (T - 0.015f) / 0.02f) : 0.0f;
        const float Hiss = (White - PrevNoise) * 0.32f * HissEnv;
        // 3. Crisp high-frequency glass shatter crackles (0.03s -> 0.42s)
        float Glass = 0.0f;
        if (T > 0.025f && T < 0.42f)
        {
            const float GlassEnv = FMath::Exp(-(T - 0.025f) * 7.5f);
            const float Shimmer = FMath::Sin(UE_TWO_PI * 3450.0f * T) * 0.35f +
                FMath::Sin(UE_TWO_PI * 5180.0f * T + 1.3f) * 0.25f +
                FMath::Sin(UE_TWO_PI * 7420.0f * T + 2.1f) * 0.20f;
            const float CrackleGate = FMath::Abs(White) > 0.68f ? 1.0f : 0.22f;
            Glass = (Shimmer * 0.65f + (White - PrevNoise) * 0.45f) * GlassEnv * CrackleGate * 0.48f;
        }
        const float Sample = FMath::Clamp((Pop + Hiss + Glass) * 0.88f, -0.98f, 0.98f);
        Pcm[I] = static_cast<int16>(Sample * 32767.0f);
    }
    if (USoundWaveProcedural* Burst = NewObject<USoundWaveProcedural>(this))
    {
        Burst->NumChannels = 1;
        Burst->SetSampleRate(SampleRate);
        Burst->Duration = 0.48f;
        Burst->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * sizeof(int16));
        if (UAudioComponent* Audio = UGameplayStatics::SpawnSoundAttached(Burst, Root, NAME_None,
            FVector(-80.0, 24.0, 92.0), EAttachLocation::KeepRelativeOffset, true, 0.92f, 1.0f))
        {
            Audio->StopDelayed(0.62f);
        }
    }
    if (AudiHornWave)
    {
        UGameplayStatics::SpawnSoundAttached(AudiHornWave, Root, NAME_None, FVector(-220.0, 0.0, 65.0),
            EAttachLocation::KeepRelativeOffset, true, 0.85f, 0.88f, 0.0f, AudiHornAttenuation);
    }
}

void UCarSpatialConfigurator::PlayGearShiftAudio()
{
    if (bMuted || !Vehicle || !Vehicle->GetRootComponent() || !Drive)
    {
        return;
    }
    USoundBase* Click = LoadObject<USoundBase>(nullptr,
        TEXT("/Game/CarConfigurator/Shared/Audio/UI/UI_Audi_Click_02_v2_Cue.UI_Audi_Click_02_v2_Cue"));
    if (!Click)
    {
        Click = SpatialConfirmAudio.Get();
    }
    if (Click)
    {
        UGameplayStatics::SpawnSoundAttached(Click, Vehicle->GetRootComponent(), NAME_None,
            Drive->SelectorCenter(), EAttachLocation::KeepRelativeOffset, true, 0.95f, 0.78f);
    }
}

void UCarSpatialConfigurator::PlayArrivalAudio()
{
    if (bMuted || !Vehicle || !Vehicle->GetRootComponent())
    {
        return;
    }
    USoundBase* Chime = SpatialConfirmAudio.Get();
    if (!Chime)
    {
        Chime = LoadObject<USoundBase>(nullptr,
            TEXT("/Game/CarConfigurator/Shared/Audio/UI/UI_Audi_Click_02_v2_Cue.UI_Audi_Click_02_v2_Cue"));
    }
    if (Chime)
    {
        UGameplayStatics::SpawnSoundAttached(Chime, Vehicle->GetRootComponent(), NAME_None,
            FVector(-75.0, 20.0, 95.0), EAttachLocation::KeepRelativeOffset, true, 1.0f, 1.18f);
    }
}

void UCarSpatialConfigurator::RecoverFromTrafficCrash()
{
    if (!Drive || !Vehicle)
    {
        return;
    }
    auto* Maps = GetWorld()->GetSubsystem<UCarDriveMap>();
    const FCarDriveRoute* Route = Maps ? Maps->GetRoute() : nullptr;
    TOptional<FTransform> SafePose = Maps ? Maps->ComputeSafeLanePose(Vehicle->GetActorLocation()) : TOptional<FTransform>{};
    if (SafePose.IsSet())
    {
        if (Route)
        {
            Maps->ClearTrafficAround(Route->Project(SafePose->GetLocation()).Distance);
        }
        Drive->RecoverFromCrash(*SafePose, OutsideSeat.IsSet() ? GetOwner() : nullptr, IsEngineOn());
    }
    else
    {
        Drive->RecoverFromCrash(Vehicle->GetActorTransform(), OutsideSeat.IsSet() ? GetOwner() : nullptr, IsEngineOn());
    }
    if (Cabin)
    {
        Cabin->SetHazardLights(false);
        Cabin->SetOncomingWarning(false);
        Cabin->ClearCrashEffects();
    }
    HideDriveEventCard();
    Status = LOCTEXT("CrashRecoveredStatus", "已回正至安全车道，可继续驾驶");
    bRefreshPanels = true;
}

void UCarSpatialConfigurator::OpenRouteSwitchFromArrival()
{
    bArrivalCardDismissed = true;
    HideDriveEventCard();
    bDriveMapPanelVisible = true;
    bVehiclePanelVisible = false;
    bCabinInteriorVisible = false;
    bWeatherPanelVisible = false;
    bCabinPanelsCollapsed = false;
    bWorldPanelsRequested = true;
    bRefreshPanels = true;
    RecallPanels();
    Status = LOCTEXT("ArrivalChooseNextRoute", "请选择下一条试驾路线");
}

FText UCarSpatialConfigurator::GetDockStatus() const
{
    if (Status.EqualTo(LOCTEXT("AimAndConfirmMenu", "看向右上方的展开菜单，捏合确认。")))
    {
        return LOCTEXT("DockGazeConfirm", "看向控件，捏合确认");
    }
    if (ShowsExplodedControls() && !IsGuideOpen())
    {
        return LOCTEXT("ExplodedDockHint", "看向部件并捏住，可拖出细看");
    }
    if (IsGuideOpen())
    {
        return LOCTEXT("GuideDockHint", "点「开始说话」，说完停一下");
    }
    if (bDriverSeated && Drive && GalleryViewIndex == DriverViewIndex &&
        (Status.EqualTo(Views[DriverViewIndex].Label) || Status.EqualTo(LOCTEXT("EngineOn", "发动机已启动")) ||
            Status.EqualTo(LOCTEXT("EngineOff", "发动机已熄火"))))
    {
        return !IsEngineOn() ? LOCTEXT("DriverNextIgnition", "点火后，选择 D 挡起步") :
            Drive->IsParked() ? LOCTEXT("DriverNextGear", "车辆已启动 · 挂 D 挡前进") :
            LOCTEXT("DriverNextSteer", "握住方向盘，右手捏合加速");
    }
    return Status;
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildAudiOptionTabs()
{
    const auto Row = SNew(SHorizontalBox);
    const FText Tabs[] = {LOCTEXT("Exterior", "外观"), LOCTEXT("Interior", "内饰"), LOCTEXT("Saved", "已存方案")};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Tabs); ++Index)
    {
        const bool bActive = AudiOptionsPage == Index;
        Row->AddSlot().FillWidth(1).Padding(3, 0)
        [Button(Tabs[Index], FOnClicked::CreateWeakLambda(this, [this, Index]
        {
            UWidgetComponent* Previous = Panels[AudiOptionsPage];
            if (Index != AudiOptionsPage && PlacedWindows.Remove(Previous) > 0)
            {
                UWidgetComponent* Next = Panels[Index];
                Next->SetWorldTransform(Previous->GetComponentTransform());
                const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
                SetWindowReadabilityReference(Next, Camera->GetComponentLocation(), Next->GetComponentScale().X);
                PlacedWindows.Add(Next);
            }
            AudiOptionsPage = Index;
            HiddenExteriorOptions = 0;
            bRefreshPanels = true;
            RecallPanels();
            return FReply::Handled();
        }), 20, bActive, 9, nullptr, bActive)];
    }
    return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryTile).Padding(FMargin(5, 4))[Row];
}

void UCarSpatialConfigurator::SetAudiOptionsOpen(bool bOpen)
{
    bShowroomStart = false;
    CloseGuide();
    SetDockToolsOpen(false);
    bExteriorOptionsVisible = bOpen;
    AudiOptionsPage = 0;
    HiddenExteriorOptions = 0;
    bVehiclePanelVisible = bWeatherPanelVisible = bDriveMapPanelVisible = bCabinPanelsCollapsed = false;
    if (!IsAudiWheelView())
    {
        bViewPanelVisible = false;
    }
    bRefreshPanels = true;
    RecallPanels();
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildControls()
{
    const auto Mode = SNew(SHorizontalBox);
    const auto Sections = SNew(SHorizontalBox);
    const auto Utilities = SNew(SHorizontalBox);
    const auto VehicleControls = SNew(SHorizontalBox);
    const auto Add = [this](SHorizontalBox& Row, FText Text, TFunction<void()> Action, bool bSelected, FName Icon)
    {
        Row.AddSlot().FillWidth(1).Padding(2, 0)
        [
            DockTile(Text, GetGalleryTexture(Icon), FOnClicked::CreateWeakLambda(this, [Action]
            {
                Action();
                return FReply::Handled();
            }), bSelected)
        ];
    };
    const auto AddDriveAction = [this, &VehicleControls](FText Text, TFunction<void()> Action, bool bSelected = false)
    {
        VehicleControls->AddSlot().FillWidth(1).Padding(2, 0)
        [
            SNew(SBox).MinDesiredWidth(112)
            [Button(Text, FOnClicked::CreateWeakLambda(this, [Action]
            {
                Action();
                return FReply::Handled();
            }), 18, bSelected, 8)]
        ];
    };
    Add(*Mode, bMixedReality ? LOCTEXT("ImmersiveMode", "沉浸") : LOCTEXT("GalleryRoom", "透视"),
        [this] { SetMixedReality(!bMixedReality); }, bMixedReality, TEXT("GlyphRoom"));
    Add(*Sections, LOCTEXT("DockVehicle", "车辆"),
        [this] { ToggleVehiclePanel(); }, !IsGuideOpen() && bVehiclePanelVisible && !bWeatherPanelVisible && !bDriveMapPanelVisible && !bCabinPanelsCollapsed,
        TEXT("GlyphCar"));
    Add(*Sections, LOCTEXT("DockViews", "视角"),
        [this] { ToggleViewPanel(); }, !IsGuideOpen() && bViewPanelVisible && !bCabinPanelsCollapsed, TEXT("GlyphCamera"));
    if (!IsYu7Comparison() && !OutsideSeat.IsSet())
    {
        Add(*Sections, IsAudiWheelView() ? LOCTEXT("DockWheel", "轮毂") : LOCTEXT("GalleryOptions", "选配"), [this]
        {
            const bool bOpen = !bExteriorOptionsVisible || bVehiclePanelVisible || bWeatherPanelVisible || bDriveMapPanelVisible ||
                IsGuideOpen() || HiddenExteriorOptions != 0;
            SetAudiOptionsOpen(bOpen);
        }, bExteriorOptionsVisible && !IsGuideOpen() &&
            !bVehiclePanelVisible && !bWeatherPanelVisible && !bDriveMapPanelVisible && !bCabinPanelsCollapsed &&
            (!bViewPanelVisible || IsAudiWheelView()),
        TEXT("GlyphPaint"));
    }
    if (IsExplodedViewOpen() || CanOpenExplodedView())
    {
        Add(*Sections, IsExplodedViewOpen() ? LOCTEXT("CancelExploded", "取消拆解") : LOCTEXT("ExplodedDock", "拆解"), [this]
        {
            IsExplodedViewOpen() ? BeginExplodedViewClose() : OpenExplodedView();
        }, IsExplodedViewOpen(), TEXT("GlyphTrim"));
    }
    if (!bMixedReality && Drive)
    {
        Add(*Sections, LOCTEXT("DriveMaps", "地图"), [this] { ToggleDriveMapPanel(); }, bDriveMapPanelVisible && !bCabinPanelsCollapsed,
            TEXT("GlyphMap"));
    }
    if (Weather.IsValid() && !bMixedReality)
    {
        Add(*Sections, LOCTEXT("PicoWeather", "天气"), [this] { ToggleWeatherPanel(); }, bWeatherPanelVisible, TEXT("GlyphWeather"));
    }
    if (CanUseGuide())
    {
        Add(*Sections, LOCTEXT("GuideDock", "讲解"), [this] { ToggleGuide(); }, IsGuideOpen(), TEXT("GlyphAudio"));
    }
    if (OutsideSeat.IsSet())
    {
        Add(*Utilities, LOCTEXT("DockExitSeat", "离座"), [this] { ExitSeat(); }, false, TEXT("GlyphExit"));
    }
    if (bDriverSeated && Drive)
    {
        if (Drive->IsElectric())
        {
            AddDriveAction(LOCTEXT("Yu7SwitchAudiDrive", "切换奥迪 A5 试驾"), [this] { SelectComparisonModel(false); }, true);
        }
        else
        {
            AddDriveAction(LOCTEXT("ScenePark", "驻车"), [this] { Drive->RequestPark(); });
            AddDriveAction(LOCTEXT("SceneEndDrive", "结束试驾"), [this] { RequestDriveConfirmation(true); });
        }
    }
    if (bMixedReality)
    {
        Add(*VehicleControls, LOCTEXT("Place", "摆放车辆"), [this] { PlaceCar(); }, bPlacingVehicle, TEXT("GlyphPlace"));
        Add(*VehicleControls, LOCTEXT("MRRotateLeft", "左转"), [this] { RotateMRVehicle(-15.0); }, false, TEXT("GlyphTurnLeft"));
        Add(*VehicleControls, LOCTEXT("MRRotateRight", "右转"), [this] { RotateMRVehicle(15.0); }, false, TEXT("GlyphTurnRight"));
        Add(*VehicleControls, LOCTEXT("MRShrink", "缩小"), [this] { SetMRVehicleScale(GetMRVehicleScale() / 1.25); }, false, TEXT("GlyphReduce"));
        Add(*VehicleControls, LOCTEXT("MREnlarge", "放大"), [this] { SetMRVehicleScale(GetMRVehicleScale() * 1.25); }, false, TEXT("GlyphEnlarge"));
        Add(*VehicleControls, LOCTEXT("MRFullSize", "原尺寸"), [this] { SetMRVehicleScale(1.0); }, false, TEXT("GlyphReset"));
    }
    Add(*Utilities, bDockToolsOpen ? LOCTEXT("DockToolsClose", "收起") : LOCTEXT("DockTools", "更多"),
        [this] { SetDockToolsOpen(!bDockToolsOpen); }, bDockToolsOpen, TEXT("GlyphMenu"));
    const auto Capsule = [](const TSharedRef<SWidget>& Widget)
    {
        return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryToolbar).Padding(FMargin(10, 8))[Widget];
    };
    const auto UnifiedDock = SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Mode]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0)[HairlineDivider(true, 38.0f)]
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Sections]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0)[HairlineDivider(true, 38.0f)]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Utilities];
    const auto Content = SNew(SVerticalBox);
    Content->AddSlot().AutoHeight()[Capsule(UnifiedDock)];
    if (bMixedReality || (bDriverSeated && Drive))
    {
        Content->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 8, 0, 0)[Capsule(VehicleControls)];
    }
    if (bDockToolsOpen)
    {
        const auto Tools = SNew(SHorizontalBox);
#if PLATFORM_ANDROID
        if (!bMixedReality)
        {
            Add(*Tools, bFrameRatePriority ? LOCTEXT("DockHighFPS", "流畅") : LOCTEXT("DockSharpView", "清晰"),
                [this] { SetFrameRatePriority(!bFrameRatePriority); }, !bFrameRatePriority, TEXT("GlyphQuality"));
        }
#endif
        Add(*Tools, bMuted ? LOCTEXT("DockUnmute", "取消静音") : LOCTEXT("DockMute", "静音"),
            [this] { ToggleAudio(); }, bMuted, bMuted ? TEXT("GlyphMute") : TEXT("GlyphAudio"));
        Add(*Tools, LOCTEXT("DockRecenter", "窗口归位"), [this] { RecallWindowLayout(); }, false, TEXT("GlyphReset"));
        Add(*Tools, LOCTEXT("GalleryResetDrive", "重开试驾"), [this] { RequestDriveConfirmation(false); }, false, TEXT("GlyphReset"));
        Content->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 8, 0, 0)[Capsule(Tools)];
    }
    if (DriveConfirmation != EDriveConfirmation::None)
    {
        Content->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 8, 0, 0)[BuildDriveConfirmation()];
    }
    if (bDriverSeated && Drive && Drive->IsElectric() && false)
    {
        auto GearButtons = SNew(SHorizontalBox);
        const auto AddGear = [this, &GearButtons](FText Text, ECarDriveGear Gear)
        {
            GearButtons->AddSlot().FillWidth(1).Padding(0, 0, 8, 0)
            [Button(Text, FOnClicked::CreateWeakLambda(this, [this, Gear]
            {
                if (SelectDriveGear(Gear) && (Gear == ECarDriveGear::Drive || Gear == ECarDriveGear::Reverse))
                {
                    bWorldPanelsRequested = false;
                    RecallPanels();
                }
                return FReply::Handled();
            }), 19)];
        };
        AddGear(LOCTEXT("Yu7MenuDrive", "制动挂 D"), ECarDriveGear::Drive);
        AddGear(LOCTEXT("Yu7MenuReverse", "制动挂 R"), ECarDriveGear::Reverse);
        AddGear(LOCTEXT("Yu7MenuNeutral", "N 空挡"), ECarDriveGear::Neutral);
        Content->AddSlot().AutoHeight().Padding(0, 6, 0, 0)[GearButtons];
    }
    Content->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 8, 0, 0)
    [
        SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryCaption).Padding(FMargin(16, 5))
        [
            SNew(STextBlock).Text_Lambda([this]
            {
                if (IsAudiXRCockpit() && GalleryViewIndex >= 0 && GalleryViewIndex < UE_ARRAY_COUNT(Views) &&
                    Status.EqualTo(Views[GalleryViewIndex].Label))
                {
                    return UsesAudiCockpitTouch() ? LOCTEXT("CockpitTouchHint", "伸出食指，轻点按钮")
                        : LOCTEXT("CockpitGazeHint", "看向按钮，捏合确认");
                }
                return GetDockStatus();
            }).Font(ShowroomFont(17)).ColorAndOpacity(Muted)
        ]
    ];
    return Content;
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildAudiCockpitControls()
{
    if (IsAudiDriving() && Weather.IsValid())
    {
        return SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryToolbar).Padding(FMargin(8, 7))
        [DockTile(LOCTEXT("PicoWeather", "天气"), GetGalleryTexture(TEXT("GlyphWeather")),
            FOnClicked::CreateWeakLambda(this, [this]
            {
                ToggleWeatherPanel();
                return FReply::Handled();
            }), bWeatherPanelVisible, true)];
    }
    const auto Dock = SNew(SHorizontalBox);
    const auto Add = [this, &Dock](const FText& Title, FName Icon, bool bSelected, TFunction<void()> Action,
        bool bDrivingWeather = false)
    {
        Dock->AddSlot().FillWidth(1).Padding(3, 0)
        [
            DockTile(Title, GetGalleryTexture(Icon), FOnClicked::CreateWeakLambda(this, [Action]
            {
                Action();
                return FReply::Handled();
            }), bSelected, bDrivingWeather)
        ];
    };
    if (IsExplodedViewOpen())
    {
        Add(LOCTEXT("CancelExploded", "取消拆解"), TEXT("GlyphTrim"), true, [this] { BeginExplodedViewClose(); });
    }
    Add(LOCTEXT("CabinControls", "座舱操作"), TEXT("GlyphCar"),
        bVehiclePanelVisible && !bCabinPanelsCollapsed, [this] { ToggleVehiclePanel(); });
    Add(LOCTEXT("Interior", "内饰"), TEXT("GlyphLeather"), bCabinInteriorVisible && !bCabinPanelsCollapsed, [this]
    {
        bCabinInteriorVisible = !bCabinInteriorVisible;
        bVehiclePanelVisible = bWeatherPanelVisible = bCabinPanelsCollapsed = false;
        bRefreshPanels = true;
        RecallPanels();
    });
    Add(LOCTEXT("ViewPositions", "观看位置"), TEXT("GlyphCamera"), bViewPanelVisible && !bCabinPanelsCollapsed,
        [this] { ToggleViewPanel(); });
    if (Weather.IsValid())
    {
        Add(LOCTEXT("PicoWeather", "天气"), TEXT("GlyphWeather"), bWeatherPanelVisible && !bCabinPanelsCollapsed,
            [this] { ToggleWeatherPanel(); }, true);
    }
    if (bDriverSeated && Drive && (Drive->HasRoute() || GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute()))
    {
        Add(LOCTEXT("ScenePark", "驻车"), TEXT("GlyphCar"), false, [this] { Drive->RequestPark(); });
        Add(LOCTEXT("SceneEndDrive", "结束试驾"), TEXT("GlyphReset"), false, [this] { RequestDriveConfirmation(true); });
    }
    Add(LOCTEXT("DockExitSeat", "离座"), TEXT("GlyphExit"), false, [this] { ExitSeat(); });
    const auto Content = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryToolbar).Padding(FMargin(8, 7))[Dock]]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 6, 0, 0)
        [
            SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryCaption).Padding(FMargin(14, 5))
            [
                SNew(STextBlock).Font(ShowroomFont(18)).ColorAndOpacity(TextColor).Text_Lambda([this]
                {
                    return !bDriverSeated && GalleryViewIndex >= 0 && GalleryViewIndex < UE_ARRAY_COUNT(Views) &&
                        Status.EqualTo(Views[GalleryViewIndex].Label)
                        ? LOCTEXT("CockpitGazeHint", "看向按钮，捏合确认") : GetDockStatus();
                })
            ]
        ];
    if (DriveConfirmation != EDriveConfirmation::None)
    {
        Content->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 7, 0, 0)[BuildDriveConfirmation()];
    }
    return Content;
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildAudiCabinPanel()
{
    const auto Content = SNew(SVerticalBox);
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
    [
        GalleryHeader(LOCTEXT("CabinControls", "座舱操作"), GetGalleryTexture(TEXT("GlyphClose")),
            FOnClicked::CreateWeakLambda(this, [this]
            {
                ToggleVehiclePanel();
                return FReply::Handled();
            }),
            IsExplodedViewOpen() ? LOCTEXT("ExplodedControlsHint", "取消拆解后可点火或操作车门、车顶等部件") : LOCTEXT("CabinControlsSub", "Audi A5 · 驾驶舱空间控制"))
    ];
    struct FControlTile
    {
        FText Title;
        FText Detail;
        FName Icon;
        bool bActive;
        TFunction<void()> Action;
    };
    const bool bDriverWindowDown = Cabin && Cabin->IsWindowLowered(false);
    const bool bPassengerWindowDown = Cabin && Cabin->IsWindowLowered(true);
    const bool bRoofOpen = (OpenVehicleActions & (1u << RoofActionIndex)) != 0;
    const bool bLightsOn = Cabin && Cabin->AreHeadlightsOn();
    const bool bEngineOn = IsEngineOn();
    const bool bDriverDoorOpen = (OpenVehicleActions & 1u) != 0;
    const bool bPassengerDoorOpen = (OpenVehicleActions & 2u) != 0;
    const FText Park = LOCTEXT("CabinParkHint", "驻车可用");
    const FText Open = LOCTEXT("GalleryPartOpen", "已打开");
    const FText Closed = LOCTEXT("GalleryPartClosed", "已关闭");
    const FControlTile Controls[] = {
        {LOCTEXT("DriverDoor", "驾驶门"), bDriverDoorOpen ? Open : Closed, TEXT("GlyphDoor"),
            bDriverDoorOpen, [this] { RunVehicleAction(0); }},
        {LOCTEXT("PassengerDoor", "副驾门"), bPassengerDoorOpen ? Open : Closed, TEXT("GlyphDoor"),
            bPassengerDoorOpen, [this] { RunVehicleAction(1); }},
        {bRoofOpen ? LOCTEXT("CabinCloseRoof", "关软顶") : LOCTEXT("CabinOpenRoof", "开软顶"), Park, TEXT("GlyphRoof"),
            bRoofOpen, [this] { RunVehicleAction(RoofActionIndex); }},
        {LOCTEXT("CabinLights", "前大灯"), bLightsOn ? Open : Closed, TEXT("GlyphPower"),
            bLightsOn, [this] { ActivateCabinControl(ECarCabinControl::Headlights, false); }},
        {LOCTEXT("CabinDriverWindow", "驾驶窗"),
            bDriverWindowDown ? LOCTEXT("WindowRaise", "已降下") : LOCTEXT("WindowLower", "已升起"), TEXT("GlyphWindow"),
            bDriverWindowDown, [this] { if (Cabin) { ActivateCabinControl(ECarCabinControl::DriverWindow, !Cabin->IsWindowLowered(false)); } }},
        {LOCTEXT("CabinPassengerWindow", "副驾窗"),
            bPassengerWindowDown ? LOCTEXT("WindowRaise", "已降下") : LOCTEXT("WindowLower", "已升起"), TEXT("GlyphWindow"),
            bPassengerWindowDown, [this] { if (Cabin) { ActivateCabinControl(ECarCabinControl::PassengerWindow, !Cabin->IsWindowLowered(true)); } }},
        {bEngineOn ? LOCTEXT("GalleryStopEngine", "熄火") : LOCTEXT("Ignition", "点火"), Park, TEXT("GlyphPower"),
            bEngineOn, [this] { RunVehicleAction(IgnitionActionIndex); }},
        {LOCTEXT("Horn", "喇叭"), FText::GetEmpty(), TEXT("GlyphAudio"), false, [this] { RunVehicleAction(HornActionIndex); }}
    };
    AddGalleryGrid(*Content, UE_ARRAY_COUNT(Controls), [this, &Controls](int32 Index)
    {
        const FControlTile& Control = Controls[Index];
        return GalleryIconTile(Control.Title, Control.Detail, GetGalleryTexture(Control.Icon),
            FOnClicked::CreateWeakLambda(this, [Action = Control.Action]
            {
                Action();
                return FReply::Handled();
            }), Control.bActive);
    });
    return Frame(Content);
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildWristMenu()
{
    struct FItem
    {
        FText Title;
        TFunction<void()> Action;
        bool bSelected;
    };
    TArray<FItem> Items;
    const auto Add = [&Items](FText Text, TFunction<void()> Action, bool bSelected = false)
    {
        Items.Add({MoveTemp(Text), MoveTemp(Action), bSelected});
    };
    const auto SeatAction = [this]
    {
        if (OutsideSeat.IsSet())
        {
            ExitSeat();
        }
        else
        {
            GoToView(DriverViewIndex);
        }
    };

    FText Title;
    switch (WristPage)
    {
    case WristVehicle:
        Title = LOCTEXT("WristVehicleTitle", "车辆操作");
        Add(LOCTEXT("WristViews", "观看位置"), [this] { ShowWristPage(WristViews); });
        Add(IsYu7Comparison() ? LOCTEXT("WristAudiA5", "切换奥迪 A5") : LOCTEXT("WristXiaomiYu7", "切换小米 YU7"),
            [this] { SelectComparisonModel(!IsYu7Comparison()); });
        for (int32 Index = 0; !IsYu7Comparison() && Index < UE_ARRAY_COUNT(VehicleActions); ++Index)
        {
            Add(VehicleActions[Index].Label, [this, Index] { RunVehicleAction(Index); });
        }
        break;
    case WristViews:
        Title = LOCTEXT("WristViewsTitle", "观看位置");
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Views); ++Index)
        {
            Add(Views[Index].Label, [this, Index] { GoToView(Index); });
        }
        if (OutsideSeat.IsSet())
        {
            Add(LOCTEXT("WristViewsExit", "退出座位"), [this] { ExitSeat(); });
        }
        break;
    case WristConfig:
        Title = LOCTEXT("WristConfiguration", "车辆配置");
        for (int32 Group = 0; Group < Current.Options.Num(); ++Group)
        {
            Add(GroupName(Group), [this, Group] { ShowWristPage(WristVariants, Group); });
        }
        Add(LOCTEXT("WristSaved", "已存方案"), [this] { ShowWristPage(WristPresets); });
        break;
    case WristVariants:
        Title = GroupName(WristGroup);
        if (UVariantSet* Set = Variants->GetVariantSet(WristGroup))
        {
            for (int32 Index = 0; Index < Set->GetNumVariants(); ++Index)
            {
                Add(VariantName(Set->GetVariant(Index), Index),
                    [this, Group = WristGroup, Index] { Select(Group, Index); }, Current.Options[WristGroup] == Index);
            }
        }
        break;
    case WristPresets:
        Title = LOCTEXT("WristPresetTitle", "配置方案");
        Add(LOCTEXT("WristSaveCurrent", "保存当前方案"), [this] { SavePreset(); });
        if (Saved)
        {
            for (int32 Index = 0; Index < Saved->Presets.Num(); ++Index)
            {
                Add(FText::Format(LOCTEXT("WristNumberedPreset", "载入方案 {0}"), FText::AsNumber(Index + 1)),
                    [this, Index] { RestorePreset(Index); });
            }
        }
        break;
    case WristSystem:
        Title = LOCTEXT("WristSystemTitle", "展厅设置");
        Add(bWorldPanelsRequested ? LOCTEXT("WristCloseFloats", "收起场景菜单") : LOCTEXT("WristOpenFloats", "展开场景菜单"),
            [this] { ToggleWorldPanels(); });
        Add(bMixedReality ? LOCTEXT("ImmersiveMode", "沉浸") : LOCTEXT("GalleryRoom", "透视"),
            [this] { SetMixedReality(!bMixedReality); });
        if (bMixedReality)
        {
            Add(LOCTEXT("WristPlaceAhead", "摆车到前方"), [this]
            {
                const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
                const FVector Forward = FRotator(0, Camera->GetComponentRotation().Yaw, 0).Vector();
                PlaceVehicleAt(Camera->GetComponentLocation() + Forward * (2.5 * GetWorld()->GetWorldSettings()->WorldToMeters));
            });
        }
        else if (Weather.IsValid())
        {
            Add(LOCTEXT("WristWeather", "天气"), [this] { ShowWristPage(WristWeather); });
        }
        Add(LOCTEXT("WristPhoto", "拍照"), [this] { TakePhoto(); });
        Add(bMuted ? LOCTEXT("WristUnmute", "取消静音") : LOCTEXT("WristMute", "静音"), [this] { ToggleAudio(); });
#if PLATFORM_ANDROID
        if (!bMixedReality)
        {
            Add(bFrameRatePriority ? LOCTEXT("WristSharp", "清晰优先") : LOCTEXT("WristFast", "流畅优先"),
                [this] { SetFrameRatePriority(!bFrameRatePriority); });
        }
#endif
        Add(LOCTEXT("ResetWindowPositions", "重置窗口"), [this] { ResetWindowPositions(); RecallPanels(); });
        break;
    case WristWeather:
        Title = LOCTEXT("WristWeatherTitle", "天气");
        if (const auto* ShowroomWeather = Weather.Get())
        {
            for (int32 Index = 0; Index < ShowroomWeather->GetPresetCount(); ++Index)
            {
                Add(ShowroomWeather->GetPresetLabel(Index), [this, Index] { SelectWeather(Index); },
                    ShowroomWeather->GetSelectedIndex() == Index);
            }
        }
        break;
    default:
        if (IsYu7Comparison())
        {
            Title = LOCTEXT("WristYu7StaticTitle", "小米 YU7 · 静态赏车");
            Add(Views[0].Label, [this] { GoToView(0); });
            Add(Views[DriverViewIndex].Label, SeatAction);
            Add(Views[DriverViewIndex + 1].Label, [this] { GoToView(DriverViewIndex + 1); });
            Add(LOCTEXT("WristReturnAudi", "切换奥迪 A5"), [this] { SelectComparisonModel(false); });
            Add(LOCTEXT("WristYu7Settings", "展厅设置"), [this] { ShowWristPage(WristSystem); });
            break;
        }
        Title = LOCTEXT("WristTitle", "车辆快控");
        Add(OpenVehicleActions & 1 ? LOCTEXT("WristCloseDriver", "关闭驾驶门") : LOCTEXT("WristOpenDriver", "打开驾驶门"),
            [this] { RunVehicleAction(0); });
        Add(OpenVehicleActions & 2 ? LOCTEXT("WristClosePassenger", "关闭副驾门") : LOCTEXT("WristOpenPassenger", "打开副驾门"),
            [this] { RunVehicleAction(1); });
        Add(OutsideSeat.IsSet() ? LOCTEXT("WristExit", "退出座位") : LOCTEXT("WristSeat", "进入驾驶位"), SeatAction);
        Add(LOCTEXT("WristConfig", "车辆配置"), [this] { ShowWristPage(WristConfig); });
        Add(LOCTEXT("WristActions", "车辆与视角"), [this] { ShowWristPage(WristVehicle); });
        Add(LOCTEXT("WristSettings", "展厅设置"), [this] { ShowWristPage(WristSystem); });
        break;
    }

    constexpr int32 PageSize = 6;
    const int32 PageCount = FMath::Max(1, FMath::DivideAndRoundUp(Items.Num(), PageSize));
    WristPageOffset = FMath::Clamp(WristPageOffset, 0, PageCount - 1);
    const auto Content = SNew(SVerticalBox);
    Content->AddSlot().AutoHeight().Padding(4, 0, 4, 8)[Label(Title, 28, TextColor, true)];
    for (int32 RowIndex = 0; RowIndex < 3; ++RowIndex)
    {
        const auto Row = SNew(SHorizontalBox);
        for (int32 Column = 0; Column < 2; ++Column)
        {
            const int32 Index = WristPageOffset * PageSize + RowIndex * 2 + Column;
            if (Items.IsValidIndex(Index))
            {
                Row->AddSlot().FillWidth(1).Padding(3, 3)
                [Button(Items[Index].Title, FOnClicked::CreateWeakLambda(this, [this, Index, Action = MoveTemp(Items[Index].Action)]
                {
                    ActivateWristAction(Index, Action);
                    return FReply::Handled();
                }), 20, Items[Index].bSelected)];
            }
            else
            {
                Row->AddSlot().FillWidth(1).Padding(3, 3)[SNew(SBox)];
            }
        }
        Content->AddSlot().FillHeight(1)[Row];
    }
    if (WristPage != WristHome)
    {
        const int32 Parent = WristPage == WristVariants || WristPage == WristPresets ? WristConfig
            : WristPage == WristViews ? WristVehicle : WristPage == WristWeather ? WristSystem : WristHome;
        const auto Footer = SNew(SHorizontalBox);
        Footer->AddSlot().FillWidth(1).Padding(3, 2)
        [Button(LOCTEXT("WristBack", "返回"), FOnClicked::CreateWeakLambda(this, [this, Parent]
        {
            ShowWristPage(Parent);
            return FReply::Handled();
        }), 17)];
        if (PageCount > 1)
        {
            Footer->AddSlot().FillWidth(1).Padding(3, 2)
            [Button(FText::Format(LOCTEXT("WristNext", "下一页 {0}/{1}"), FText::AsNumber(WristPageOffset + 1), FText::AsNumber(PageCount)),
                FOnClicked::CreateWeakLambda(this, [this, PageCount]
                {
                    WristPageOffset = (WristPageOffset + 1) % PageCount;
                    bWristRefresh = true;
                    return FReply::Handled();
                }), 17)];
        }
        Content->AddSlot().AutoHeight()[Footer];
    }
    return Frame(Content);
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildViewPanel()
{
    const auto Content = SNew(SVerticalBox);
    const bool bComparingYu7 = IsYu7Comparison();
    const bool bCompactCabin = OutsideSeat.IsSet() && !bComparingYu7;
    TSharedPtr<SWidget> PhotoOrb = HeaderOrbButton(GetGalleryTexture(TEXT("GlyphCamera")), LOCTEXT("Photo", "拍照"),
        FOnClicked::CreateWeakLambda(this, [this]
        {
            TakePhoto();
            return FReply::Handled();
        }));
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 14)
    [
        GalleryHeader(LOCTEXT("ViewPositions", "观看位置"), GetGalleryTexture(TEXT("GlyphClose")),
            FOnClicked::CreateWeakLambda(this, [this]
            {
                ToggleViewPanel();
                return FReply::Handled();
            }),
            bCompactCabin ? LOCTEXT("CabinViewSubtitle", "切换座舱内视角") : LOCTEXT("ShowroomViewSubtitle", "轻点切换展厅与座舱机位"),
            PhotoOrb)
    ];
    AddGalleryGrid(*Content, bCompactCabin ? UE_ARRAY_COUNT(Views) - DriverViewIndex : UE_ARRAY_COUNT(Views),
        [this, bComparingYu7, bCompactCabin](int32 Item)
    {
        const int32 Index = bCompactCabin ? DriverViewIndex + Item : Item;
        const auto Click = FOnClicked::CreateWeakLambda(this, [this, Index]
        {
            GoToView(Index);
            return FReply::Handled();
        });
        const bool bSelected = Index == GalleryViewIndex;
        const FName Icon = Views[Index].bCabin ? TEXT("GlyphSeat") : (Index == WheelViewIndex ? TEXT("GlyphWheel") : TEXT("GlyphCar"));
        UTexture2D* Photo = bComparingYu7 ? nullptr : GetGalleryTexture(FName(*(FString(TEXT("View-")) + Views[Index].Id)));
        return Photo ? PhotoCard(Views[Index].Label, Photo, Click, bSelected, bCompactCabin ? 82 : 102, 21)
            : GalleryIconTile(Views[Index].Label, FText::GetEmpty(), GetGalleryTexture(Icon), Click, bSelected);
    }, bCompactCabin ? 3 : 4);
    return Frame(Content);
}

bool UCarSpatialConfigurator::IsExplodedViewOpen() const
{
    return ExplodedView && ExplodedView->IsOpen() && !IsYu7Comparison();
}

bool UCarSpatialConfigurator::ShowsExplodedControls() const
{
    return IsExplodedViewOpen() && !OutsideSeat.IsSet() && !bWeatherPanelVisible && !bDriveMapPanelVisible &&
        !bVehiclePanelVisible && !bExteriorOptionsVisible;
}

bool UCarSpatialConfigurator::CanOpenExplodedView() const
{
    return Vehicle && Drive && Drive->IsParked() && !OutsideSeat.IsSet() && !IsYu7Comparison() &&
        !GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute();
}

void UCarSpatialConfigurator::OpenExplodedView()
{
    if (IsExplodedViewOpen() || !CanOpenExplodedView())
    {
        return;
    }
    if (IsRoofAnimating() || bResettingDriveRear || IsEngineOn())
    {
        Status = LOCTEXT("ExplodedWait", "熄火并等车顶停稳后，可查看拆解");
        return;
    }
    EndMRVehicleGrab();
    SetDockToolsOpen(false);
    bPlacingVehicle = false;
    CloseWristMenu();
    if (!ExplodedView)
    {
        ExplodedView = NewObject<UCarExplodedView>(this);
    }
    if (!ExplodedView->Open(*Vehicle))
    {
        Status = LOCTEXT("ExplodedUnavailable", "暂时无法加载奥迪 A5 的拆解模型");
        return;
    }
    if (!ExplodedBadge)
    {
        ExplodedBadge = CreatePanel(TEXT("ExplodedPartLabel"), FIntPoint(330, 55), true);
        ExplodedBadge->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ExplodedBadge->SetWorldScale3D(FVector(.148 / MenuRasterScale));
        SetMenuWidget(ExplodedBadge, SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryCaption)
            .HAlign(HAlign_Center).VAlign(VAlign_Center)
            [
                SNew(STextBlock).Font(ShowroomFont(26)).ColorAndOpacity(CarSpatialStyle::GalleryAccent)
                .Text_Lambda([this] { return ExplodedView->GetSelectionLabel(); })
            ]);
    }
    ResetWindowPositions();
    bVehiclePanelVisible = bExteriorOptionsVisible = bViewPanelVisible = bWeatherPanelVisible = bDriveMapPanelVisible = false;
    bShowroomStart = bCabinPanelsCollapsed = false;
    bWorldPanelsRequested = true;
    bRefreshPanels = true;
    bPanelsReady = false;
    ApplyRenderProfile();
    UE_LOG(LogTemp, Display, TEXT("CarExploded opened mode=%s"), bMixedReality ? TEXT("MR") : TEXT("VR"));
}

void UCarSpatialConfigurator::BeginExplodedViewClose()
{
    if (IsExplodedViewOpen())
    {
        ExplodedView->BeginClose();
    }
}

void UCarSpatialConfigurator::CloseExplodedView(bool bRefresh, bool bResetWindows)
{
    if (!ExplodedView || !ExplodedView->IsOpen())
    {
        return;
    }
    ExplodedView->Close();
    ExplodedBadge->SetVisibility(false);
    if (bResetWindows)
    {
        ResetWindowPositions();
    }
    if (bRefresh)
    {
        bRefreshPanels = true;
        bPanelsReady = false;
        ApplyRenderProfile();
    }
    UE_LOG(LogTemp, Display, TEXT("CarExploded closed restored=%d"), Vehicle && !Vehicle->IsHidden());
}

void UCarSpatialConfigurator::SetExplodedStage(int32 Stage)
{
    ExplodedView->SetStage(Stage);
    ApplyRenderProfile();
    bRefreshPanels = true;
}

void UCarSpatialConfigurator::UpdateExplodedView(float DeltaTime)
{
    if (!IsExplodedViewOpen())
    {
        return;
    }
    const bool bWasReturning = ExplodedView->IsReturning();
    ExplodedView->Update(DeltaTime);
    if (ExplodedView->IsClosing() && !ExplodedView->IsReturning())
    {
        CloseExplodedView(true, false);
        return;
    }
    if (bWasReturning && !ExplodedView->IsReturning())
    {
        ApplyRenderProfile();
    }
    const TOptional<FVector> Anchor = ExplodedView->GetSelectionAnchor();
    ExplodedBadge->SetVisibility(Anchor.IsSet());
    if (Anchor)
    {
        const FVector Eye = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation();
        const FVector Position = *Anchor + FVector::UpVector * 17.0;
        ExplodedBadge->SetWorldLocationAndRotation(Position, (Eye - Position).Rotation());
    }
}

bool UCarSpatialConfigurator::CanUseGuide() const
{
    return IsExplodedViewOpen() || CanOpenExplodedView();
}

bool UCarSpatialConfigurator::IsGuideOpen() const
{
    return Guide && Guide->IsOpen();
}

void UCarSpatialConfigurator::ToggleGuide()
{
    if (IsGuideOpen())
    {
        CloseGuide();
    }
    else if (CanUseGuide())
    {
        if (!Guide)
        {
            Guide = NewObject<UCarGuide>(this);
        }
        Guide->Open();
        if (IsExplodedViewOpen()) { Guide->NarrateModule(ExplodedView->GetNarrationClip()); }
        SetDockToolsOpen(false);
        bWorldPanelsRequested = true;
        bViewPanelVisible = false;
        PlacedWindows.Remove(Panels[ViewPanelIndex]);
        UE_LOG(LogTemp, Display, TEXT("CarGuide opened mode=%s exploded=%d"),
            bMixedReality ? TEXT("MR") : TEXT("VR"), IsExplodedViewOpen());
    }
    bRefreshPanels = true;
    RecallPanels();
}

void UCarSpatialConfigurator::CloseGuide()
{
    if (IsGuideOpen())
    {
        Guide->Close();
        PlacedWindows.Remove(Panels[ViewPanelIndex]);
        bRefreshPanels = true;
        bPanelsReady = false;
    }
}

void UCarSpatialConfigurator::AskGuide(int32 Topic, bool bVoice)
{
    bGuideResizeRequested = IsExplodedViewOpen();
    if (!IsGuideOpen())
    {
        return;
    }
    const FText Overview = LOCTEXT("GuideOverviewFacts", "这辆奥迪 A5 是展厅里的敞篷车型。你可以看看车身、轮毂和驾驶舱，坐进主驾体验仪表和车机，也可以在展厅打开拆解，查看各个总成。");
    const FText Roof = LOCTEXT("GuideRoofFacts", "这台展车配有软顶。停车挂 P 挡，在车辆操作面板选择敞篷车顶，就能观察软顶与后围的联动。拆解时可以单独查看车顶总成。");
    const FText DriveFacts = LOCTEXT("GuideDriveFacts", "在展厅的地图面板选择试驾公路并进入。坐进主驾，点火后挂 D 挡，用方向盘控制方向。试驾时可在车内打开天气面板。");
    const FText Topics[] = {LOCTEXT("GuideQuestionOverview", "介绍这辆奥迪 A5"),
        LOCTEXT("GuideQuestionRoof", "敞篷车顶怎么使用？"), LOCTEXT("GuideQuestionDrive", "怎么开始试驾？")};
    const FString SceneFacts = FString::Printf(TEXT("车型：奥迪 A5 敞篷展车。当前模式：%s。%s %s %s"),
        bMixedReality ? TEXT("混合现实") : TEXT("虚拟展厅"), *Overview.ToString(), *Roof.ToString(), *DriveFacts.ToString());
    FString Context = SceneFacts;
    FText Local = LOCTEXT("GuideNoLocalAnswer", "本地资料可以介绍这辆展车、敞篷和试驾。云端恢复后再试这个问题。");
    FString Question = Guide->GetQuestion().ToString();
    if (Topic == 0) { Local = Overview; }
    if (Topic == 1) { Local = Roof; }
    if (Topic == 2) { Local = DriveFacts; }
    if (Topic >= 0 && Topic < UE_ARRAY_COUNT(Topics))
    {
        Question = Topics[Topic].ToString();
    }
    if (IsExplodedViewOpen() && ExplodedView->GetSelection() != INDEX_NONE)
    {
        const FText Part = ExplodedView->GetSelectionLabel();
        const FText Details = ExplodedView->GetSelectionDescription();
        Context += FString::Printf(TEXT(" 当前选中的部件：%s。%s"), *Part.ToString(), *Details.ToString());
        if (Topic == 3 || bVoice)
        {
            Question = FString::Printf(TEXT("讲讲当前选中的%s。"), *Part.ToString());
            Local = FText::Format(LOCTEXT("GuidePartFacts", "{0}。{1}"), Part, Details);
        }
    }
    if (bVoice)
    {
        Guide->Listen(MoveTemp(Context), MoveTemp(Local));
    }
    else
    {
        Guide->Ask(MoveTemp(Question), Context, Local);
    }
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildGuidePanel()
{
    using namespace CarSpatialStyle;
    const bool bPartsGuide = IsExplodedViewOpen();
    const auto DetailsOpen = MakeShared<bool>(false);
    const auto TranscriptOpen = MakeShared<bool>(!bPartsGuide);
    const auto MakeButton = [](TAttribute<FText> Caption, FOnClicked Click, bool bPrimary = false)
    {
        return SNew(SSpatialGlassButton)
            .ButtonStyle(bPrimary ? &PrimaryPillButton() : &GalleryButton(false))
            .ContentPadding(FMargin(14, 10))
            .CornerRadius(bPrimary ? 24.0f : 18.0f)
            .HoverScale(1.032f)
            .bLightActive(bPrimary)
            .OnClicked(MoveTemp(Click))
            [FitSingleLine(SNew(STextBlock).Font(ShowroomFont(bPrimary ? 22 : 19, bPrimary ? ECarFontWeight::Bold : ECarFontWeight::Medium))
                .ColorAndOpacity(bPrimary ? ObsidianInk : GalleryInk).Text(MoveTemp(Caption)))];
    };
    auto Wave = SNew(SHorizontalBox);
    for (const float Height : {13.f, 24.f, 34.f, 24.f, 13.f})
    {
        Wave->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(1.5f, 0)
        [
            SNew(SBox).WidthOverride(4).HeightOverride(Height)
            [SNew(SBorder).BorderImage(&GuideWave).BorderBackgroundColor(GalleryAccent)]
        ];
    }
    const auto Header = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 16, 0)
            [SNew(SBox).WidthOverride(60).HeightOverride(60)
                [SNew(SBorder).BorderImage(&GuideEcho).HAlign(HAlign_Center).VAlign(VAlign_Center)[Wave]]]
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
            [SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("GuideTitle", "展厅讲解"), 30, GalleryInk, true)]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                [SNew(STextBlock).Font(ShowroomFont(18, ECarFontWeight::Regular)).ColorAndOpacity(GallerySubtle).Text_Lambda([this]
                {
                    return IsExplodedViewOpen() && ExplodedView->GetSelection() != INDEX_NONE
                        ? ExplodedView->GetSelectionLabel() : LOCTEXT("GuideDisplayCar", "奥迪 A5 敞篷展车 · AI 语音导览");
                })]]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                GalleryHeader(FText::GetEmpty(), GetGalleryTexture(TEXT("GlyphClose")),
                    FOnClicked::CreateWeakLambda(this, [this]
                    {
                        ToggleGuide();
                        return FReply::Handled();
                    }))
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[HairlineDivider()];

    auto Topics = SNew(SHorizontalBox);
    const FText Labels[] = {LOCTEXT("GuideOverview", "认识这辆车"), LOCTEXT("GuideRoof", "了解敞篷"),
        LOCTEXT("GuideDrive", "如何试驾"), LOCTEXT("GuidePart", "讲解零件")};
    const int32 TopicCount = IsExplodedViewOpen() ? UE_ARRAY_COUNT(Labels) : UE_ARRAY_COUNT(Labels) - 1;
    for (int32 Index = 0; Index < TopicCount; ++Index)
    {
        Topics->AddSlot().FillWidth(1).Padding(0, 0, 6, 0)
        [SNew(SBox).HeightOverride(52).IsEnabled_Lambda([this, Index]
        {
            return !Guide->IsBusy() && (Index != 3 || (IsExplodedViewOpen() && ExplodedView->GetSelection() != INDEX_NONE));
        })
            [MakeButton(Labels[Index], FOnClicked::CreateWeakLambda(this, [this, Index, DetailsOpen]
            {
                *DetailsOpen = false;
                AskGuide(Index);
                return FReply::Handled();
            }))]];
    }
    static const FEditableTextBoxStyle TextInputStyle = FEditableTextBoxStyle(
        FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox"))
        .SetBackgroundImageNormal(GalleryCaption).SetBackgroundImageHovered(GalleryCaption)
        .SetBackgroundImageFocused(GalleryCaption).SetForegroundColor(GalleryInk);
    const auto TextInput = SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
        [SNew(SEditableTextBox).Style(&TextInputStyle).Font(ShowroomFont(26))
            .Padding(FMargin(14, 10)).HintText(LOCTEXT("GuideQuestionHint", "输入问题"))
            .IsReadOnly_Lambda([this] { return Guide->IsBusy(); })
            .Text_Lambda([this] { return Guide->GetQuestion(); })
            .OnTextChanged_Lambda([this](const FText& Value) { Guide->SetQuestion(Value.ToString()); })
            .OnTextCommitted_Lambda([this, DetailsOpen](const FText& Value, ETextCommit::Type Commit)
            {
                if (Commit == ETextCommit::OnEnter && !Guide->IsBusy() && !Value.IsEmptyOrWhitespace())
                {
                    Guide->SetQuestion(Value.ToString());
                    *DetailsOpen = false;
                    AskGuide();
                }
            })]
        + SHorizontalBox::Slot().AutoWidth()
        [SNew(SBox).IsEnabled_Lambda([this] { return !Guide->IsBusy() && !Guide->GetQuestion().IsEmptyOrWhitespace(); })
            [MakeButton(LOCTEXT("GuideSend", "发送"), FOnClicked::CreateWeakLambda(this, [this, DetailsOpen]
            {
                *DetailsOpen = false;
                AskGuide();
                return FReply::Handled();
            }), true)]];

    const auto Transcript = SNew(SScrollBox)
        + SScrollBox::Slot().HAlign(HAlign_Right).Padding(0, 0, 6, 13)
        [
            SNew(SBorder).BorderImage(&GuideEcho).Padding(FMargin(14, 8))
                .Visibility_Lambda([this] { return Guide->GetSubmittedQuestion().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
                [SNew(STextBlock).Font(ShowroomFont(25)).ColorAndOpacity(GalleryInk).WrapTextAt(568)
                    .Text_Lambda([this] { return Guide->GetSubmittedQuestion(); })]
        ]
        + SScrollBox::Slot().Padding(0, 0, 10, 4)
            [SNew(STextBlock).Font(ShowroomFont(29)).ColorAndOpacity(GalleryInk).WrapTextAt(bPartsGuide ? 510 : 652).LineHeightPercentage(1.18f)
            .Text_Lambda([this] { return Guide->GetAnswer(); })];

    const auto Conversation = SNew(SWidgetSwitcher).WidgetIndex_Lambda([this, DetailsOpen, TranscriptOpen, bPartsGuide]
        {
            if (bPartsGuide && !*DetailsOpen && !*TranscriptOpen) { return 3; }
            return *DetailsOpen ? 2 : Guide->GetSubmittedQuestion().IsEmpty() ? 0 : 1;
        })
        + SWidgetSwitcher::Slot()
        [SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [Label(LOCTEXT("GuideWelcome", "想了解这辆车的什么？"), 42, GalleryInk, true)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0)
            [SNew(STextBlock).Font(ShowroomFont(26)).ColorAndOpacity(GalleryMuted).WrapTextAt(640).Text(
                PLATFORM_ANDROID ? LOCTEXT("GuideWelcomeVoice", "可以问我敞篷怎么开，也可以问拆解里的零件。")
                : LOCTEXT("GuideWelcomeText", "可以试试下方的话题，或输入自己的问题。"))]]
        + SWidgetSwitcher::Slot()[Transcript]
        + SWidgetSwitcher::Slot()
        [SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
            [Label(LOCTEXT("GuideTopics", "选个话题"), 29, GalleryInk, true)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 20)[Topics]
            + SVerticalBox::Slot().AutoHeight()[TextInput]]
        + SWidgetSwitcher::Slot()
        [SNew(SBox).IsEnabled_Lambda([this] { return IsExplodedViewOpen() && ExplodedView->GetSelection() != INDEX_NONE && !Guide->IsBusy(); })
            [MakeButton(LOCTEXT("GuideListenToPart", "听内置讲解"), FOnClicked::CreateWeakLambda(this, [this]
            {
                Guide->NarrateModule(ExplodedView->GetNarrationClip());
                return FReply::Handled();
            }), true)]];
    auto Ornament = SNew(SHorizontalBox);
#if PLATFORM_ANDROID
    Ornament->AddSlot().FillWidth(1).Padding(0, 0, 9, 0)
    [SNew(SBox).HeightOverride(58).IsEnabled_Lambda([this] { return !Guide->IsBusy() || Guide->IsListening(); })
        [MakeButton(TAttribute<FText>::CreateLambda([this]
        {
            return Guide->IsListening() ? LOCTEXT("GuideMicCancel", "取消语音") :
                Guide->GetPhase() == ECarGuidePhase::Speaking ? LOCTEXT("GuideInterrupt", "打断并提问") :
                Guide->HasAnswer() ? LOCTEXT("GuideFollowUp", "继续提问") : LOCTEXT("GuideMicAsk", "开始说话");
        }), FOnClicked::CreateWeakLambda(this, [this, DetailsOpen, Transcript]
        {
            if (Guide->IsListening())
            {
                Guide->StopListening();
            }
            else
            {
                *DetailsOpen = false;
                Transcript->ScrollToStart();
                AskGuide(INDEX_NONE, true);
            }
            return FReply::Handled();
        }), true)]];
#endif
    Ornament->AddSlot().AutoWidth().Padding(0, 0, 9, 0)
    [SNew(SBox).MinDesiredWidth(114).HeightOverride(58)
        .Visibility_Lambda([this] { return Guide->HasAnswer() ? EVisibility::Visible : EVisibility::Collapsed; })
        .IsEnabled_Lambda([this] { return !Guide->IsBusy(); })
        [MakeButton(TAttribute<FText>::CreateLambda([this]
        {
            return Guide->GetPhase() == ECarGuidePhase::Speaking || Guide->GetPhase() == ECarGuidePhase::PreparingSpeech
                ? LOCTEXT("GuideStopReading", "停止播报") : LOCTEXT("GuideReplay", "重播");
        }), FOnClicked::CreateWeakLambda(this, [this]
        {
            const ECarGuidePhase Phase = Guide->GetPhase();
            if (Phase == ECarGuidePhase::Speaking || Phase == ECarGuidePhase::PreparingSpeech)
            {
                Guide->StopReading();
            }
            else
            {
                Guide->ReadAnswer();
            }
            return FReply::Handled();
        }))]];
    Ornament->AddSlot().AutoWidth().Padding(0, 0, 9, 0)
    [SNew(SBox).MinDesiredWidth(86).HeightOverride(58)
        .Visibility_Lambda([this, DetailsOpen, Transcript, TranscriptOpen]
        {
            return !*DetailsOpen && *TranscriptOpen && Guide->HasAnswer() && Transcript->GetScrollOffsetOfEnd() > 2.f
                ? EVisibility::Visible : EVisibility::Collapsed;
        })
        [MakeButton(TAttribute<FText>::CreateLambda([Transcript]
        {
            return Transcript->GetScrollOffset() >= Transcript->GetScrollOffsetOfEnd() - 2.f
                ? LOCTEXT("GuideScrollStart", "开头") : LOCTEXT("GuideScrollNext", "下文");
        }), FOnClicked::CreateWeakLambda(this, [Transcript]
        {
            const float End = Transcript->GetScrollOffsetOfEnd();
            const float Offset = Transcript->GetScrollOffset();
            Transcript->SetScrollOffset(Offset >= End - 2.f ? 0.f : FMath::Min(End, Offset + 173.f));
            UE_LOG(LogTemp, Display, TEXT("CarGuide transcript paged"));
            return FReply::Handled();
        }))]];
    if (bPartsGuide)
    {
        Ornament->AddSlot().AutoWidth().Padding(0, 0, 6, 0)
        [SNew(SBox).HeightOverride(58).Visibility_Lambda([this]
        {
            return Guide->HasAnswer() ? EVisibility::Visible : EVisibility::Collapsed;
        })[MakeButton(TAttribute<FText>::CreateLambda([TranscriptOpen]
        {
            return *TranscriptOpen ? LOCTEXT("HidePartTranscript", "收字幕") : LOCTEXT("ShowPartTranscript", "字幕");
        }), FOnClicked::CreateWeakLambda(this, [this, DetailsOpen, TranscriptOpen, Transcript]
        {
            *DetailsOpen = false;
            *TranscriptOpen = !*TranscriptOpen;
            bGuideResizeRequested = true;
            Transcript->ScrollToStart();
            UE_LOG(LogTemp, Display, TEXT("CarGuide part transcript open=%d"), *TranscriptOpen);
            return FReply::Handled();
        }))]];
    }
    Ornament->AddSlot().AutoWidth()
    [SNew(SBox).MinDesiredWidth(98).HeightOverride(58)
        [MakeButton(TAttribute<FText>::CreateLambda([DetailsOpen]
        {
            return *DetailsOpen ? LOCTEXT("GuideHideMore", "收起") : LOCTEXT("GuideShowMore", "更多");
        }), FOnClicked::CreateWeakLambda(this, [this, DetailsOpen, Transcript, bPartsGuide]
        {
            *DetailsOpen = !*DetailsOpen;
            bGuideResizeRequested = bPartsGuide;
            Transcript->ScrollToStart();
            UE_LOG(LogTemp, Display, TEXT("CarGuide options open=%d"), *DetailsOpen);
            return FReply::Handled();
        }))]];

    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [SNew(SBorder).BorderImage(&GalleryWindow).Padding(FMargin(28, 24, 28, 19))
            [SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()[Header]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0)
                [SNew(SBox).HeightOverride_Lambda([bPartsGuide, DetailsOpen, TranscriptOpen]() -> FOptionalSize
                {
                    return bPartsGuide && !*DetailsOpen && !*TranscriptOpen ? 60.0f : 254.0f;
                })[Conversation]]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
                [SNew(STextBlock).Font(ShowroomFont(20)).ColorAndOpacity(GalleryAccent).WrapTextAt(680)
                    .Text_Lambda([this]
                    {
                        switch (Guide->GetPhase())
                        {
                        case ECarGuidePhase::Listening: return LOCTEXT("GuideListening", "正在听 · 说完停一下");
                        case ECarGuidePhase::Transcribing: return LOCTEXT("GuideRecognizing", "正在识别语音");
                        case ECarGuidePhase::Thinking: return LOCTEXT("GuideThinking", "正在为你找答案");
                        case ECarGuidePhase::PreparingSpeech: return LOCTEXT("GuideVoicing", "正在准备播报");
                        case ECarGuidePhase::Speaking: return LOCTEXT("GuideSpeaking", "正在播报");
                        default: return Guide->GetStatus();
                        }
                    })]]]
        + SVerticalBox::Slot().AutoHeight().Padding(12, 8, 12, 0)
        [SNew(SBorder).BorderImage(&GalleryToolbar).Padding(FMargin(9, 6))[Ornament]];
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildExplodedPanel()
{
    const auto Content = SNew(SVerticalBox);
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
    [
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("ExplodedTitle", "奥迪 A5 · 爆炸拆解"), 28, TextColor, true)]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                [RegularLabel(LOCTEXT("ExplodedSub", "凝视任意部件并捏住即可拖出细看"), 16, CarSpatialStyle::GallerySubtle)]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
            [Button(LOCTEXT("GuideThisPart", "讲解零件"), FOnClicked::CreateWeakLambda(this, [this]
            {
                ToggleGuide();
                return FReply::Handled();
            }), 19, IsGuideOpen(), 9, GetGalleryTexture(TEXT("GlyphAudio")), IsGuideOpen())]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [GalleryHeader(FText::GetEmpty(), GetGalleryTexture(TEXT("GlyphClose")),
                FOnClicked::CreateWeakLambda(this, [this]
                {
                    BeginExplodedViewClose();
                    return FReply::Handled();
                }))]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[HairlineDivider()]
    ];
    const FText Stages[] = {LOCTEXT("Whole", "整车"), LOCTEXT("Assemblies", "总成"), LOCTEXT("Details", "零件")};
    const auto StageRow = SNew(SHorizontalBox);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Stages); ++Index)
    {
        const bool bStageActive = ExplodedView->GetStage() == Index;
        StageRow->AddSlot().FillWidth(1).Padding(3, 0)
        [
            Button(Stages[Index], FOnClicked::CreateWeakLambda(this, [this, Index]
            {
                SetExplodedStage(Index);
                return FReply::Handled();
            }), 21, bStageActive, 9, nullptr, bStageActive)
        ];
    }
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
    [SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryTile).Padding(FMargin(5, 4))[StageRow]];
    AddGalleryGrid(*Content, UCarExplodedView::GetGroupCount(), [this](int32 Group)
    {
        const auto Action = FOnClicked::CreateWeakLambda(this, [this, Group]
        {
            if (ExplodedView->GetStage() == 0)
            {
                SetExplodedStage(1);
            }
            ExplodedView->SelectGroup(Group);
            if (IsGuideOpen()) { Guide->NarrateModule(ExplodedView->GetNarrationClip()); }
            bRefreshPanels = true;
            return FReply::Handled();
        });
        return SNew(SBox).HeightOverride(56).IsEnabled(ExplodedView->GetGroupPartCount(Group) != 0)
        [
            Button(UCarExplodedView::GetGroupLabel(Group), Action, 19, ExplodedView->GetSelection() == Group, 6,
                GetGalleryTexture(UCarExplodedView::GetGroupIcon(Group)))
        ];
    });
    Content->AddSlot().AutoHeight().Padding(0, 5, 0, 10)
    [
        SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryCaption).Padding(FMargin(12, 8))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [SNew(STextBlock).Font(ShowroomFont(23)).ColorAndOpacity(CarSpatialStyle::GalleryAccent)
                .Text_Lambda([this] { return ExplodedView->GetSelectionLabel(); })]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
            [SNew(STextBlock).Font(ShowroomFont(19)).ColorAndOpacity(TextColor)
                .Text_Lambda([this] { return ExplodedView->GetSelectionDescription(); })]
        ]
    ];
    const bool bIsolated = ExplodedView->IsIsolated();
    Content->AddSlot().AutoHeight()
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 6, 0)
        [
            SNew(SBox).IsEnabled(ExplodedView->GetSelection() != INDEX_NONE)
            [
                Button(bIsolated ? LOCTEXT("ShowAll", "显示全部") : LOCTEXT("Isolate", "仅看选中"),
                    FOnClicked::CreateWeakLambda(this, [this]
                    {
                        ExplodedView->ToggleIsolation();
                        ApplyRenderProfile();
                        bRefreshPanels = true;
                        return FReply::Handled();
                    }), 21, bIsolated, 8)
            ]
        ]
        + SHorizontalBox::Slot().FillWidth(1)
        [
            Button(LOCTEXT("Reassemble", "一键还原"), FOnClicked::CreateWeakLambda(this, [this]
            {
                BeginExplodedViewClose();
                return FReply::Handled();
            }), 21, false, 8, GetGalleryTexture(TEXT("GlyphReset")))
        ]
    ];
    return Frame(Content);
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildVehiclePanel()
{
    const auto Content = SNew(SVerticalBox);
    const bool bComparingYu7 = IsYu7Comparison();
    if (ShouldShowAudiWelcome())
    {
        const auto Actions = SNew(SHorizontalBox);
        const auto Add = [this, &Actions](const FText& Title, FName Glyph, TFunction<void()> Action, bool bPrimary = false)
        {
            Actions->AddSlot().FillWidth(1).Padding(4, 0)
            [DockTile(Title, GetGalleryTexture(Glyph), FOnClicked::CreateWeakLambda(this, [this, Action]
            {
                bShowroomStart = false;
                Action();
                bRefreshPanels = true;
                return FReply::Handled();
            }), bPrimary)];
        };
        Add(LOCTEXT("ShowroomStartLook", "看车"), TEXT("GlyphCar"), [] {}, true);
        Add(LOCTEXT("GalleryOptions", "选配"), TEXT("GlyphPaint"), [this] { SetAudiOptionsOpen(true); });
        if (IsExplodedViewOpen() || CanOpenExplodedView())
        {
            Add(LOCTEXT("ExplodedDock", "拆解"), TEXT("GlyphTrim"), [this] { OpenExplodedView(); });
        }
        Add(LOCTEXT("ShowroomStartDrive", "试驾"), TEXT("GlyphMap"), [this] { ToggleDriveMapPanel(); });
        return Frame(SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(4, 0, 0, 4)
            [Label(LOCTEXT("ShowroomStartTitle", "奥迪 A5"), 36, TextColor, true)]
            + SVerticalBox::Slot().AutoHeight().Padding(4, 0, 0, 14)
            [RegularLabel(LOCTEXT("ShowroomStartSub", "空间交互展厅 · 眼动凝视并捏合确认"), 17, CarSpatialStyle::GallerySubtle)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)[HairlineDivider()]
            + SVerticalBox::Slot().AutoHeight()
            [SNew(SBorder).BorderImage(&CarSpatialStyle::GalleryTile).Padding(FMargin(8, 6))[Actions]]);
    }
    auto HeaderActions = SNew(SHorizontalBox);
    if (!bComparingYu7 && !bMixedReality)
    {
        HeaderActions->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
        [
            SNew(SBox).HeightOverride(44).MinDesiredWidth(134)
            [Button(LOCTEXT("EnterDriverShortcut", "进入主驾"), FOnClicked::CreateWeakLambda(this, [this]
            {
                GoToView(DriverViewIndex);
                return FReply::Handled();
            }), 18, true, 8, GetGalleryTexture(TEXT("GlyphSeat")), true)]
        ];
    }
    HeaderActions->AddSlot().AutoWidth().VAlign(VAlign_Center)
    [
        HeaderOrbButton(GetGalleryTexture(bMuted ? TEXT("GlyphMute") : TEXT("GlyphAudio")),
            bMuted ? LOCTEXT("Unmute", "取消静音") : LOCTEXT("Mute", "静音"),
            FOnClicked::CreateWeakLambda(this, [this]
            {
                ToggleAudio();
                return FReply::Handled();
            }), bMuted)
    ];
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
    [
        GalleryHeader(LOCTEXT("Interact", "车辆操作"), GetGalleryTexture(TEXT("GlyphClose")),
            FOnClicked::CreateWeakLambda(this, [this]
            {
                ToggleVehiclePanel();
                return FReply::Handled();
            }),
            IsExplodedViewOpen() ? LOCTEXT("ExplodedControlsHint", "取消拆解后可点火或操作车门、车顶等部件") : bComparingYu7 ? LOCTEXT("Yu7PanelSub", "小米 YU7 · 空间对比展车") : LOCTEXT("AudiPanelSub", "Audi A5 Cabriolet · 空间展厅"),
            HeaderActions)
    ];
    Content->AddSlot().AutoHeight().Padding(2, 0, 0, 8)[Label(LOCTEXT("ComparingModels", "车型对比"), 20, Muted, true)];
    auto Cards = SNew(SHorizontalBox);
    for (int32 Index = 0; Index < 2; ++Index)
    {
        const FText Choices[] = {LOCTEXT("SelectAudi", "奥迪 A5"), LOCTEXT("SelectYu7", "小米 YU7")};
        const auto Click = FOnClicked::CreateWeakLambda(this, [this, Index]
        {
            SelectComparisonModel(Index == 1);
            return FReply::Handled();
        });
        const bool bSelected = (Index == 1) == bComparingYu7;
        Cards->AddSlot().FillWidth(1).Padding(0, 0, Index == 0 ? 10 : 0, 0)
        [
            PhotoCard(Choices[Index], GetGalleryTexture(Index == 0 ? TEXT("Audi") : TEXT("Yu7")), Click, bSelected, 92, 21)
        ];
    }
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 14)[Cards];
    if (!bComparingYu7)
    {
        Content->AddSlot().AutoHeight().Padding(2, 0, 0, 8)[Label(LOCTEXT("BodyAndCabinControls", "车身与座舱控制"), 20, Muted, true)];
        // Row 1: Exterior openings (Doors, Roof, Trunk); Row 2: Power & Cabin (Ignition, Window, Seat, Horn)
        static constexpr int32 ActionOrder[] = {
            0, 1, RoofActionIndex, TrunkActionIndex,
            IgnitionActionIndex, WindowActionIndex, SeatActionIndex, HornActionIndex
        };
        AddGalleryGrid(*Content, UE_ARRAY_COUNT(ActionOrder), [this](int32 SlotIndex)
        {
            const int32 Index = ActionOrder[SlotIndex];
            const FName Icons[] = {TEXT("GlyphDoor"), TEXT("GlyphDoor"), TEXT("GlyphPower"), TEXT("GlyphAudio"),
                TEXT("GlyphWindow"), TEXT("GlyphRoof"), TEXT("GlyphSeat"), TEXT("GlyphTrunk")};
            const bool bOpen = (OpenVehicleActions & (1 << Index)) != 0;
            bool bSelected = false;
            FText Title = VehicleActions[Index].Label;
            FText State;
            switch (Index)
            {
            case IgnitionActionIndex:
                bSelected = IsEngineOn();
                Title = bSelected ? LOCTEXT("GalleryStopEngine", "熄火") : Title;
                State = bSelected ? LOCTEXT("GalleryEngineOn", "已启动") : LOCTEXT("GalleryEngineOff", "未启动");
                break;
            case WindowActionIndex:
                bSelected = Cabin ? Cabin->IsWindowLowered(false) : bOpen;
                State = bSelected ? LOCTEXT("GalleryWindowDown", "已降下") : LOCTEXT("GalleryWindowUp", "已升起");
                break;
            case 0:
            case 1:
            case RoofActionIndex:
            case TrunkActionIndex:
                bSelected = bOpen;
                State = bOpen ? LOCTEXT("GalleryPartOpen", "已打开") : LOCTEXT("GalleryPartClosed", "已关闭");
                break;
            default:
                break;
            }
            const auto Tile = GalleryIconTile(Title, State, GetGalleryTexture(Icons[Index]),
                FOnClicked::CreateWeakLambda(this, [this, Index]
                {
                    RunVehicleAction(Index);
                    return FReply::Handled();
                }), bSelected);
            Tile->SetEnabled(!IsExplodedViewOpen() || Index == HornActionIndex);
            return Tile;
        });
    }
    return Frame(Content);
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildWeatherPanel()
{
    ACarPicoWeather* ShowroomWeather = Weather.Get();
    const bool bCompactCabin = OutsideSeat.IsSet() && !IsYu7Comparison();
    static const TMap<FName, const TCHAR*> Icons = {
        {TEXT("Clear_Skies"), TEXT("Clear-Skies")}, {TEXT("Partly_Cloudy"), TEXT("PartlyCloudy")},
        {TEXT("Cloudy"), TEXT("Cloudy")}, {TEXT("Overcast"), TEXT("Overcast")}, {TEXT("Foggy"), TEXT("Foggy")},
        {TEXT("Rain_Light"), TEXT("LightRain")}, {TEXT("Rain"), TEXT("Rain")}, {TEXT("Rain_Thunderstorm"), TEXT("Thunderstorms")},
        {TEXT("Snow_Light"), TEXT("Light_Snow")}, {TEXT("Snow"), TEXT("Snow")}, {TEXT("Snow_Blizzard"), TEXT("Blizzard")},
        {TEXT("Sand_Dust_Calm"), TEXT("Dust")}, {TEXT("Sand_Dust_Storm"), TEXT("DustStorm")}
    };
    const auto Content = SNew(SVerticalBox);
    Content->AddSlot().AutoHeight().Padding(0, 0, 0, 14)
    [
        GalleryHeader(bCompactCabin ? LOCTEXT("PicoWeather", "天气") : LOCTEXT("WeatherTitle", "展厅天气"),
            GetGalleryTexture(TEXT("GlyphClose")),
            FOnClicked::CreateWeakLambda(this, [this]
            {
                ToggleWeatherPanel();
                return FReply::Handled();
            }),
            bCompactCabin ? FText::GetEmpty() : LOCTEXT("WeatherSubtitle", "实时切换展厅光影与天气氛围"))
    ];
    AddGalleryGrid(*Content, ShowroomWeather->GetPresetCount(), [this, ShowroomWeather, bCompactCabin](int32 Index)
    {
        const FName Preset = ShowroomWeather->GetPresetId(Index);
        const FText Title = ShowroomWeather->GetPresetLabel(Index);
        const bool bSelected = ShowroomWeather->GetSelectedIndex() == Index;
        const auto Click = FOnClicked::CreateWeakLambda(this, [this, Index]
        {
            SelectWeather(Index);
            return FReply::Handled();
        });
        if (UTexture2D* Photo = GetGalleryTexture(FName(*(TEXT("Weather-") + Preset.ToString()))))
        {
            return PhotoCard(Title, Photo, Click, bSelected, bCompactCabin ? 64 : 86, 22);
        }
        const TCHAR* const* Match = Icons.Find(Preset);
        const TCHAR* Icon = Match ? *Match : TEXT("Unknown");
        const FName Asset(*FString::Printf(TEXT("/Game/UltraDynamicSky/Textures/Icons/Weather/Symbols/%s.%s"), Icon, Icon));
        return GalleryIconTile(Title, FText::GetEmpty(), GetGalleryTexture(Asset), Click, bSelected);
    }, bCompactCabin ? 5 : 4);
    return Frame(Content);
}

void UCarSpatialConfigurator::ToggleWeatherPanel()
{
    if (bMixedReality || !Weather.IsValid())
    {
        return;
    }
    const bool bOpen = !bWeatherPanelVisible || IsGuideOpen();
    CloseGuide();
    SetDockToolsOpen(false);
    bExteriorOptionsVisible = false;
    bWeatherPanelVisible = bOpen;
    if (OutsideSeat.IsSet() && !IsYu7Comparison())
    {
        bVehiclePanelVisible = bCabinInteriorVisible = false;
    }
    bDriveMapPanelVisible = false;
    bCabinPanelsCollapsed = false;
    bRefreshPanels = true;
    RecallPanels();
}

void UCarSpatialConfigurator::SelectWeather(int32 Index)
{
    if (!bMixedReality && Weather.IsValid() && Weather->SelectPreset(Index))
    {
        ApplyRenderProfile();
        Status = Weather->GetPresetLabel(Index);
        bWristRefresh = bRefreshPanels = true;
    }
}

void UCarSpatialConfigurator::TakePhoto()
{
    FScreenshotRequest::RequestScreenshot(false);
    Status = LOCTEXT("PhotoRequested", "已请求拍照");
}

void UCarSpatialConfigurator::ToggleAudio()
{
    if (FAudioDeviceHandle Audio = GetWorld()->GetAudioDevice())
    {
        bMuted = !bMuted;
        Audio->SetTransientPrimaryVolume(bMuted ? 0.0f : 1.0f);
        bRefreshPanels = true;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial audio muted=%d"), bMuted);
    }
}

void UCarSpatialConfigurator::ToggleVehiclePanel()
{
    const bool bOpen = IsGuideOpen() || bCabinPanelsCollapsed || bCabinInteriorVisible ||
        bWeatherPanelVisible || bDriveMapPanelVisible || !bVehiclePanelVisible;
    CloseGuide();
    SetDockToolsOpen(false);
    bExteriorOptionsVisible = false;
    bVehiclePanelVisible = bOpen;
    bCabinInteriorVisible = false;
    bCabinPanelsCollapsed = false;
    bWeatherPanelVisible = false;
    bDriveMapPanelVisible = false;
    bRefreshPanels = true;
    RecallPanels();
}

void UCarSpatialConfigurator::ToggleViewPanel()
{
    const bool bOpen = IsGuideOpen() || !bViewPanelVisible;
    CloseGuide();
    SetDockToolsOpen(false);
    bExteriorOptionsVisible = false;
    bViewPanelVisible = bOpen;
    bCabinPanelsCollapsed = false;
    bRefreshPanels = true;
    RecallPanels();
}

void UCarSpatialConfigurator::ToggleDriveMapPanel()
{
    if (bMixedReality || !Drive)
    {
        return;
    }
    const bool bOpen = !bDriveMapPanelVisible || IsGuideOpen();
    CloseGuide();
    SetDockToolsOpen(false);
    bExteriorOptionsVisible = false;
    bDriveMapPanelVisible = bOpen;
    DriveMapPreview = static_cast<int32>(GetWorld()->GetSubsystem<UCarDriveMap>()->GetSelected());
    bWorldPanelsRequested = true;
    bCabinPanelsCollapsed = false;
    bWeatherPanelVisible = false;
    bRefreshPanels = true;
    RecallPanels();
}

TSharedRef<SWidget> UCarSpatialConfigurator::BuildDriveMapPanel()
{
    const UCarDriveMap* MapSystem = GetWorld()->GetSubsystem<UCarDriveMap>();
    const ECarDriveMap Preview = DriveMaps[DriveMapPreview];
    const FCarDriveRoute Route = UCarDriveMap::BuildRoute(Preview, FTransform::Identity);
    const FText Details = Route.Samples.IsEmpty() ? UCarDriveMap::GetDescription(Preview) :
        FText::Format(LOCTEXT("DriveMapDetails", "{0}  ·  {1} 米"),
            UCarDriveMap::GetDescription(Preview), FText::AsNumber(FMath::RoundToInt((Route.Length() - FCarDriveRoute::StagingCm) / 100.0)));
    const FText ShortMapNames[] = {
        LOCTEXT("ShortShowroom", "盐湖展厅"),
        LOCTEXT("ShortSaltLake", "盐湖公路"),
        LOCTEXT("ShortMountain", "山间公路"),
        LOCTEXT("ShortCoast", "滨海小镇")
    };
    auto Buttons = SNew(SHorizontalBox);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(DriveMaps); ++Index)
    {
        Buttons->AddSlot().FillWidth(1).Padding(3, 0)
        [
            PhotoCard(ShortMapNames[Index], GetGalleryTexture(DriveMapPhotos[Index]),
                FOnClicked::CreateWeakLambda(this, [this, Index]
                {
                    if (GetWorld()->GetSubsystem<UCarDriveMap>()->GetSelected() != DriveMaps[Index])
                    {
                        SelectDriveMap(DriveMaps[Index]);
                    }
                    return FReply::Handled();
                }), DriveMapPreview == Index, 82, 19)
        ];
    }
    return Frame(
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
        [GalleryHeader(LOCTEXT("RoutePickerTitle", "选择路线"), GetGalleryTexture(TEXT("GlyphClose")),
            FOnClicked::CreateWeakLambda(this, [this] { ToggleDriveMapPanel(); return FReply::Handled(); }),
            FText::Format(LOCTEXT("CurrentDriveMap", "当前位置 · {0}"), UCarDriveMap::GetName(MapSystem->GetSelected())))]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)[Buttons]
        + SVerticalBox::Slot().AutoHeight()[SNew(SDriveMapPreview).Map(Preview).Overview(Route.Overview)]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 10)[RegularLabel(Details, 17, CarSpatialStyle::GallerySubtle)]
    );
}

bool UCarSpatialConfigurator::SelectDriveMap(ECarDriveMap Map)
{
    if (!Drive || bMixedReality)
    {
        Status = LOCTEXT("DriveMapVRRequired", "请在虚拟展厅或试驾公路中切换地图");
        UE_LOG(LogTemp, Display, TEXT("CarDriveMap change blocked"));
        return false;
    }
    auto* Maps = GetWorld()->GetSubsystem<UCarDriveMap>();
    const bool bSameMap = Maps->GetSelected() == Map;
    if (!Maps->Select(Map, ShowroomTransform, GetMRVehicle()))
    {
        Status = LOCTEXT("DriveMapUnavailable", "无法加载试驾地图");
        return false;
    }
    ResetDriveSession(UCarDriveMap::GetName(Map), bSameMap);
    return true;
}

void UCarSpatialConfigurator::ChooseDesktopDriveMap(int32 Index)
{
    if (bDriveMapPanelVisible && bWorldPanelsRequested && Index >= 0 && Index < UE_ARRAY_COUNT(DriveMaps))
    {
        if (GetWorld()->GetSubsystem<UCarDriveMap>()->GetSelected() != DriveMaps[Index])
        {
            SelectDriveMap(DriveMaps[Index]);
        }
    }
}

void UCarSpatialConfigurator::DesktopDriveCommand(char Command)
{
    if (!Drive || Drive != AudiDrive || UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
    {
        return;
    }
    if (Command == 'V')
    {
        bDriverSeated ? ExitSeat() : GoToView(DriverViewIndex);
        return;
    }
    if (!bDriverSeated)
    {
        return;
    }
    switch (Command)
    {
    case 'I': RunVehicleAction(IgnitionActionIndex); break;
    case 'P': Drive->RequestPark(); break;
    case 'F': SelectDriveGear(ECarDriveGear::Drive); break;
    case 'B': SelectDriveGear(ECarDriveGear::Reverse); break;
    default: break;
    }
}

void UCarSpatialConfigurator::SetFrameRatePriority(bool bEnabled)
{
#if PLATFORM_ANDROID
    bFrameRatePriority = bEnabled;
    const float Resolution = ApplyRenderProfile();
    bRefreshPanels = true;
    Status = bEnabled ? LOCTEXT("FrameRateMode", "流畅优先") : LOCTEXT("DetailMode", "清晰优先");
    UE_LOG(LogTemp, Display, TEXT("CarSpatial high FPS=%d scale=%.0f"), bEnabled, Resolution);
#endif
}

float UCarSpatialConfigurator::ApplyRenderProfile()
{
#if PLATFORM_ANDROID
    const bool bSeated = OutsideSeat.IsSet();
    if (!bGPUPerformanceHintSent &&
        UHMDFunctionLibraryPICO::SetPerformanceSettingsPICO(
            EPerfSettingsDomainPICO::GPU, EPerfSettingsLevelPICO::SustainedHigh))
    {
        bGPUPerformanceHintSent = true;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial OpenXR GPU sustained-high hint accepted"));
    }
    ACarPicoWeather* ShowroomWeather = Weather.Get();
    const bool bExploded = IsExplodedViewOpen() && (ExplodedView->GetStage() != 0 || ExplodedView->IsReturning());
    const bool bPartsIsolated = bExploded && ExplodedView->IsIsolated();
    constexpr uint16 ExteriorShapeActions = 3u | (1u << RoofActionIndex) | (1u << TrunkActionIndex);
    const bool bExteriorShapeNeedsLiveShadow = !bSeated && (IsAudiWheelView() ||
        (OpenVehicleActions & ExteriorShapeActions) != 0 || IsRoofAnimating());
    const bool bAudi = !IsYu7Comparison();
    const bool bDynamicSun = !bFrameRatePriority && !bMixedReality && !bExploded &&
        (!bAudi || bExteriorShapeNeedsLiveShadow);
    if (ShowroomWeather)
    {
        const bool bProjectCarShadow = (bAudi || bFrameRatePriority || bExploded) &&
            !bDynamicSun && !bSeated && !bPartsIsolated;
        ShowroomWeather->SetMobileShadowProfile(bDynamicSun, bProjectCarShadow);
    }
    auto& Console = IConsoleManager::Get();
    if (IConsoleVariable* Shadows = Console.FindConsoleVariable(TEXT("r.ShadowQuality")))
    {
        const int32 Quality = bDynamicSun ? 2 : 0;
        if (Shadows->GetInt() != Quality)
        {
            Shadows->Set(Quality, ECVF_SetByGameOverride);
        }
    }
    if (IConsoleVariable* Sharpening = Console.FindConsoleVariable(TEXT("r.Mobile.PICO.SharpeningSetting")))
    {
        const int32 Quality = bFrameRatePriority ? 0 : (bSeated ? 2 : 1);
        if (Sharpening->GetInt() != Quality)
        {
            Sharpening->Set(Quality, ECVF_SetByGameOverride);
        }
    }
    if (IConsoleVariable* Resolution = Console.FindConsoleVariable(TEXT("xr.SecondaryScreenPercentage.HMDRenderTarget")))
    {
        const int32 ShowroomWeatherIndex = !bMixedReality && ShowroomWeather
            ? ShowroomWeather->GetSelectedIndex() : INDEX_NONE;
        const float ExteriorScale = ShowroomWeatherIndex == 0 ? 52.0f : (ShowroomWeatherIndex == 7 ? 49.0f : 45.0f);
        const float SeatedScale = bMixedReality || bReduceMovingCabinGeometry ? 55.0f : 64.0f;
        const float PerformanceScale = bSeated ? SeatedScale : ExteriorScale;
        // Reserve GPU time for traffic, precipitation and the mirror when driving.
        float DetailScale = bSeated ? 66.0f : 62.0f;
        if (bSeated && bReduceMovingCabinGeometry)
        {
            const bool bDensePrecipitation = ShowroomWeatherIndex != INDEX_NONE &&
                ShowroomWeather->HasDensePrecipitationSelected();
            DetailScale = bDensePrecipitation ? 61.0f : 64.0f;
        }
        if (bAudi)
        {
            DetailScale += bSeated ? 1.0f : (bExteriorShapeNeedsLiveShadow ? 0.0f : 2.0f);
        }
        const float TargetScale = bFrameRatePriority ? PerformanceScale : DetailScale;
        if (!FMath::IsNearlyEqual(Resolution->GetFloat(), TargetScale))
        {
            Resolution->Set(TargetScale, ECVF_SetByGameOverride);
        }
        return Resolution->GetFloat();
    }
#elif PLATFORM_WINDOWS
    // The spatial showroom and its roads share a low-intensity weather lighting rig.
    auto& Exposure = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->PostProcessSettings;
    const bool bRoadCabin = OutsideSeat.IsSet() && !bMixedReality && GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute();
    const bool bUseShowroomExposure = bRoadCabin || IsExplodedViewOpen() || (!OutsideSeat.IsSet() && Weather.IsValid());
    Exposure.bOverride_AutoExposureMinBrightness = bUseShowroomExposure;
    Exposure.bOverride_AutoExposureMaxBrightness = bUseShowroomExposure;
    if (bUseShowroomExposure)
    {
        Exposure.AutoExposureMinBrightness = Exposure.AutoExposureMaxBrightness = 6.4f;
    }
#endif
    return 0.0f;
}

void UCarSpatialConfigurator::Back()
{
    if (DriveConfirmation != EDriveConfirmation::None)
    {
        DriveConfirmation = EDriveConfirmation::None;
        bRefreshPanels = true;
        bPanelsReady = false;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial drive confirmation cancelled"));
    }
    else if (bDockToolsOpen)
    {
        SetDockToolsOpen(false);
    }
    else if (IsGuideOpen())
    {
        CloseGuide();
        RecallPanels();
    }
    else if (MRVehicleGrab || bPlacingVehicle)
    {
        EndMRVehicleGrab();
        bPlacingVehicle = false;
    }
    else if (bWeatherPanelVisible)
    {
        ToggleWeatherPanel();
    }
    else if (bDriveMapPanelVisible)
    {
        ToggleDriveMapPanel();
    }
    else if (bWorldPanelsRequested && !bCabinPanelsCollapsed && bViewPanelVisible)
    {
        ToggleViewPanel();
    }
    else if (bWorldPanelsRequested && !bCabinPanelsCollapsed && (bVehiclePanelVisible || bCabinInteriorVisible))
    {
        bVehiclePanelVisible = bCabinInteriorVisible = false;
        bRefreshPanels = true;
        RecallPanels();
    }
    else if (bWorldPanelsRequested && ShowsExplodedControls())
    {
        ToggleWorldPanels();
    }
    else if (OutsideSeat.IsSet())
    {
        ExitSeat();
    }
    else if (bWorldPanelsRequested && bExteriorOptionsVisible)
    {
        bExteriorOptionsVisible = false;
        bRefreshPanels = true;
        RecallPanels();
    }
    else
    {
        RecallPanels();
    }
}

void UCarSpatialConfigurator::RunVehicleAction(int32 Index, bool bForReset)
{
    if (!Vehicle || IsYu7Comparison() || (!bForReset && Index != HornActionIndex && IsExplodedViewOpen()) || Index < 0 || Index >= UE_ARRAY_COUNT(VehicleActions))
    {
        return;
    }
#if PLATFORM_ANDROID
    if (Index == HornActionIndex)
    {
        PlayAudiHorn();
        Status = VehicleActions[Index].Label;
        bRefreshPanels = true;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial vehicle horn speed=1"));
        return;
    }
#endif
    if (bResettingDriveRear && !bForReset &&
        (Index == IgnitionActionIndex || Index == RoofActionIndex || Index == TrunkActionIndex))
    {
        Status = LOCTEXT("DriveResetRearBusy", "正在复位车顶和后备厢");
        return;
    }
    if (Cabin && Index < UE_ARRAY_COUNT(DoorCommandTime))
    {
        if (Drive && !Drive->IsParked())
        {
            Status = LOCTEXT("PhysicalDoorParkFirst", "请先停车并挂入 P 挡");
            return;
        }
        const uint16 Flag = 1u << Index;
        const bool bOpen = (OpenVehicleActions & Flag) == 0;
        if (Cabin->SetDoor(Index == 1, bOpen))
        {
            OpenVehicleActions ^= Flag;
            Status = VehicleActions[Index].Label;
            bWristRefresh = bRefreshPanels = true;
            ApplyRenderProfile();
        }
        return;
    }
    if (Index == WindowActionIndex && Cabin)
    {
        ActivateCabinControl(ECarCabinControl::DriverWindow, !Cabin->IsWindowLowered(false));
        return;
    }
    UFunction* Function = Vehicle->FindFunction(TEXT("StartAnimation"));
    const auto* Animation = Function ? FindFProperty<FByteProperty>(Function, TEXT("Animation")) : nullptr;
    const auto* SpeedScale = Function ? FindFProperty<FDoubleProperty>(Function, TEXT("SpeedScale")) : nullptr;
    const FVehicleAction& Action = VehicleActions[Index];
    const double Now = GetWorld()->GetTimeSeconds();
    if (Index < UE_ARRAY_COUNT(DoorCommandTime) && Now - DoorCommandTime[Index] < DoorReversalDelay)
    {
        Status = LOCTEXT("DoorInMotion", "车门正在移动");
        UE_LOG(LogTemp, Display, TEXT("CarSpatial vehicle %s repeated command ignored"), Action.Id);
        return;
    }
    const int64 Item = Animation && Animation->Enum ? Animation->Enum->GetValueByNameString(Action.BlueprintItem) : INDEX_NONE;
    if (Item == INDEX_NONE || !SpeedScale)
    {
        Status = LOCTEXT("InvalidAnimation", "无法执行此车辆操作。");
        UE_LOG(LogTemp, Error, TEXT("CarSpatial could not resolve vehicle action %s"), Action.Id);
        return;
    }
    const uint16 Flag = 1u << Index;
    const bool bEngineAction = Index == IgnitionActionIndex;
    const bool bEngineWasOn = bEngineAction && IsEngineOn();
    const bool bTrunkAction = Index == TrunkActionIndex;
    const bool bRoofAction = Index == RoofActionIndex;
    if (Drive && !Drive->IsParked() && (bEngineWasOn || bTrunkAction || bRoofAction || Index < UE_ARRAY_COUNT(DoorCommandTime)))
    {
        Status = LOCTEXT("VehicleParkFirst", "请先停车并挂入 P 挡");
        return;
    }
    const FBoolProperty* TrunkOpen = nullptr;
    if (bTrunkAction || bRoofAction)
    {
        TrunkOpen = FindFProperty<FBoolProperty>(Vehicle->GetClass(), TEXT("isTrunkOpen"));
        if (IsRoofAnimating() ||
            (bRoofAction && TrunkOpen && TrunkOpen->GetPropertyValue_InContainer(Vehicle)))
        {
            Status = LOCTEXT("RearOpeningBusy", "请等敞篷车顶停止或关闭后备厢后再操作。");
            UE_LOG(LogTemp, Display, TEXT("CarSpatial rear action %s blocked by trunk or roof"), Action.Id);
            return;
        }
    }
    const bool bWasOpen = bTrunkAction && TrunkOpen
        ? TrunkOpen->GetPropertyValue_InContainer(Vehicle) : (OpenVehicleActions & Flag) != 0;
    const bool bOpening = bEngineAction ? !bEngineWasOn : Action.bMomentary || !bWasOpen;
    FStructOnScope Parameters(Function);
    Animation->SetPropertyValue_InContainer(Parameters.GetStructMemory(), static_cast<uint8>(Item));
    // The factory trunk timeline selects its own direction from isTrunkOpen.
    // A negative scale on closing distorts the rib and lid pose instead of reversing playback.
    const double PlaybackScale = bTrunkAction || bOpening ? 1.0 : -1.0;
    SpeedScale->SetPropertyValue_InContainer(Parameters.GetStructMemory(), PlaybackScale);
#if PLATFORM_ANDROID
    SetVehiclePoseTickEnabled(true);
    if (bRoofAction || bTrunkAction)
    {
        SetRearCompartmentVisible(true);
        GetWorld()->GetTimerManager().SetTimer(RearCompartmentTimer,
            this, &UCarSpatialConfigurator::UpdateRearCompartmentVisibility, 15.0f, false);
    }
    if (bRoofAction)
    {
        SetVehicleClothActive(true);
        GetWorld()->GetTimerManager().SetTimer(VehicleClothIdleTimer,
            FTimerDelegate::CreateUObject(this, &UCarSpatialConfigurator::SetVehicleClothActive, false), 15.0f, false);
    }
#endif
    Vehicle->ProcessEvent(Function, Parameters.GetStructMemory());
    if (Index < UE_ARRAY_COUNT(DoorCommandTime))
    {
        DoorCommandTime[Index] = Now;
        bWristRefresh = true;
    }
    if (bEngineAction)
    {
        OpenVehicleActions = bOpening ? OpenVehicleActions | Flag : OpenVehicleActions & ~Flag;
        const bool bRunning = IsEngineOn();
        OpenVehicleActions = bRunning ? OpenVehicleActions | Flag : OpenVehicleActions & ~Flag;
        if (!bForReset && bRunning != bEngineWasOn)
        {
            PlayIgnitionAudio(bRunning);
        }
        bWristRefresh = true;
        bRefreshPanels = true;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial engine running=%d"), bRunning);
    }
    else if (bTrunkAction && TrunkOpen)
    {
        OpenVehicleActions = TrunkOpen->GetPropertyValue_InContainer(Vehicle)
            ? OpenVehicleActions | Flag : OpenVehicleActions & ~Flag;
    }
    else if (!Action.bMomentary)
    {
        OpenVehicleActions ^= Flag;
    }
#if PLATFORM_ANDROID
    FTimerManager& Timers = GetWorld()->GetTimerManager();
    if (bRoofAction || bTrunkAction)
    {
        ApplyRenderProfile();
    }
    Timers.SetTimer(VehiclePoseIdleTimer,
        FTimerDelegate::CreateUObject(this, &UCarSpatialConfigurator::SetVehiclePoseTickEnabled, false), 15.0f, false);
    if (bEngineAction && Drive)
    {
        Timers.ClearTimer(PrepareDriveRouteTimer);
        if (bDriverSeated && IsEngineOn())
        {
            Timers.SetTimer(PrepareDriveRouteTimer, FTimerDelegate::CreateUObject(Drive.Get(), &UCarVRDrive::PrepareRoute), 1.5f, false);
        }
    }
#endif
    Status = bEngineAction ? (IsEngineOn() ? LOCTEXT("EngineOn", "发动机已启动") : LOCTEXT("EngineOff", "发动机已熄火")) : Action.Label;
    bRefreshPanels = true;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial vehicle %s speed=%d"), Action.Id, bOpening ? 1 : -1);
}

void UCarSpatialConfigurator::UpdateExteriorOcclusion()
{
#if PLATFORM_ANDROID
    if (IConsoleVariable* Queries = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AllowOcclusionQueries")))
    {
        const bool bEnable = !OutsideSeat.IsSet() && !bMixedReality;
        if (Queries->GetBool() != bEnable)
        {
            Queries->Set(int32(bEnable), ECVF_SetByGameOverride, ExteriorOcclusionTag);
            UE_LOG(LogTemp, Display, TEXT("CarSpatial exterior occlusion enabled=%d"), Queries->GetBool());
        }
    }
#endif
}

void UCarSpatialConfigurator::UpdateRearCompartmentVisibility()
{
#if PLATFORM_ANDROID
    if (IsRoofAnimating())
    {
        GetWorld()->GetTimerManager().SetTimer(RearCompartmentTimer,
            this, &UCarSpatialConfigurator::UpdateRearCompartmentVisibility, 0.5f, false);
        return;
    }
#endif
    constexpr uint16 RearOpeningMask = (1u << RoofActionIndex) | (1u << TrunkActionIndex);
    SetRearCompartmentVisible((OpenVehicleActions & RearOpeningMask) != 0);
    ApplyRenderProfile();
}

void UCarSpatialConfigurator::SetRearCompartmentVisible(bool bVisible)
{
    int32 Changed = 0;
    for (const TWeakObjectPtr<UStaticMeshComponent>& Part : RearCompartmentMeshes)
    {
        if (UStaticMeshComponent* Mesh = Part.Get(); Mesh && Mesh->IsVisible() != bVisible)
        {
            Mesh->SetVisibility(bVisible);
            ++Changed;
        }
    }
    if (Changed)
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial enclosed trunk visible=%d meshes=%d"), bVisible, Changed);
    }
}

bool UCarSpatialConfigurator::IsRoofAnimating() const
{
    const auto* Animating = IsValid(Vehicle)
        ? FindFProperty<FBoolProperty>(Vehicle->GetClass(), TEXT("ConvertibleTopAnimating")) : nullptr;
    return Animating && Animating->GetPropertyValue_InContainer(Vehicle);
}

bool UCarSpatialConfigurator::IsEngineOn() const
{
    if (Drive && Drive->IsElectric())
    {
        return bYu7Ready;
    }
    const FBoolProperty* State = Vehicle ? FindFProperty<FBoolProperty>(Vehicle->GetClass(), TEXT("isEngineOpen")) : nullptr;
    return State ? State->GetPropertyValue_InContainer(Vehicle) : (OpenVehicleActions & (1u << IgnitionActionIndex)) != 0;
}

FVector UCarSpatialConfigurator::GetIgnitionPosition() const
{
    return Vehicle->GetActorTransform().TransformPosition(
        ShowroomTransform.InverseTransformPosition(VehicleActions[IgnitionActionIndex].Hotspot));
}

void UCarSpatialConfigurator::UpdateIgnitionTouch(const FXRHandTrackingState& Left, const FXRHandTrackingState& Right)
{
    const bool bSeated = IsValid(Vehicle) && !IsYu7Comparison() && OutsideSeat.IsSet() && (!bDriverSeated || !Drive || Drive->IsParked());
    const double Scale = GetWorld()->GetWorldSettings()->WorldToMeters;
    const FVector Center = bSeated ? GetIgnitionPosition() : FVector::ZeroVector;
    FVector SurfaceNormal = FVector::UpVector;
    if (bSeated)
    {
        const FTransform Car = Vehicle->GetActorTransform();
        // Match the slope of the original center-console surface at FP_Engine.
        SurfaceNormal = Car.TransformVectorNoScale(
            ShowroomTransform.InverseTransformVectorNoScale(FVector(0.08, -0.66, 1.0))).GetSafeNormal();
    }
    const FXRHandTrackingState* Hands[] = {&Left, &Right};
    bool bContact = false;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Hands); ++Index)
    {
        if (!bSeated || !IsHandTracked(*Hands[Index]))
        {
            PreviousIgnitionTip[Index].Reset();
            bIgnitionTouchReady[Index] = false;
            continue;
        }
        const FVector Tip = (Hands[Index]->HandKeyLocations[IndexTip] - Center) / Scale;
        const double Depth = FVector::DotProduct(Tip, SurfaceNormal);
        if (Depth >= 0.022)
        {
            bIgnitionTouchReady[Index] = true;
        }
        else if (bIgnitionTouchReady[Index] && PreviousIgnitionTip[Index].IsSet())
        {
            constexpr double Top = 0.008;
            const FVector& Previous = *PreviousIgnitionTip[Index];
            const double PreviousDepth = FVector::DotProduct(Previous, SurfaceNormal);
            if (PreviousDepth > Top && Depth <= Top)
            {
                const FVector Impact = FMath::Lerp(Previous, Tip, (PreviousDepth - Top) / (PreviousDepth - Depth));
                if ((Impact - SurfaceNormal * Top).SizeSquared() <= FMath::Square(0.019))
                {
                    bContact = true;
                    bIgnitionTouchReady[Index] = false;
                }
            }
        }
        PreviousIgnitionTip[Index] = Tip;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    if (bContact && Now - LastIgnitionTouch >= 0.45)
    {
        LastIgnitionTouch = Now;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial ignition fingertip contact"));
        RunVehicleAction(IgnitionActionIndex);
    }
}

void UCarSpatialConfigurator::UpdateCockpitHint(const FVector& Eye, const FVector& Aim, double Now)
{
    FVector Anchor = FVector::ZeroVector;
    FName Key;
    FText Text;
    bool bPhysical = false;
    const double WorldToMeters = GetWorld()->GetWorldSettings()->WorldToMeters;
    if (IsAudiXRCockpit() && Cabin && Drive && !Drive->HasWheelGrip() && !Drive->IsHoldingSelector() && !WindowDrag)
    {
        const FHitResult Hit = TracePanel(Eye, Aim);
        if (const auto* Panel = Cast<UWidgetComponent>(Hit.GetComponent()))
        {
            if (Panel == HandMenuEntry)
            {
                Key = Panel->GetFName();
                Text = bWorldPanelsRequested ? LOCTEXT("CloseWorldPanel", "收起菜单") : LOCTEXT("OpenWorldPanel", "展开菜单");
            }
            else if (Panel == Pointer->GetHoveredWidgetComponent())
            {
                if (const auto Target = InteractiveWidgetUnder(*Pointer))
                {
                    const auto Hint = Target->GetMetaData<FCockpitHintMetadata>();
                    Text = Hint ? Hint->Text : LOCTEXT("CabinPinch", "看向按钮，捏合确认");
                    Key = FName(*Text.ToString());
                }
            }
            Anchor = Hit.ImpactPoint;
        }
        else
        {
            double Best = 1.0;
            const auto Consider = [&](FName Id, const FVector& Position, double Radius, const FText& Hint)
            {
                const FVector Offset = Position - Eye;
                const double Depth = Offset | Aim;
                const double RelativeDistance = (Offset - Aim * Depth).SizeSquared() / FMath::Square(Radius);
                if (Depth >= 0.14 * WorldToMeters && Depth < 1.25 * WorldToMeters && RelativeDistance < Best)
                {
                    Best = RelativeDistance;
                    Key = Id;
                    Text = Hint;
                    Anchor = Position;
                    bPhysical = true;
                }
            };
            const bool bParked = Drive->IsParked();
            if (bDriverSeated)
            {
                const FTransform Car = Vehicle->GetActorTransform();
                const FVector Wheel = Drive->WheelCenter();
                for (const double Side : {-1.0, 1.0})
                {
                    Consider(TEXT("Wheel"), Car.TransformPosition(Wheel + FVector(0, Side * 17, 0)), 7.0,
                        LOCTEXT("HintWheel", "方向盘 · 右手握持，捏合加速"));
                }
                Consider(TEXT("Selector"), Car.TransformPosition(Drive->SelectorCenter()), 6.5,
                    LOCTEXT("HintSelector", "挡杆 · 轻推拉换挡，或看上方 P/R/N/D 轻捏直选"));
            }
            if (bParked)
            {
                Consider(TEXT("Ignition"), GetIgnitionPosition(), 4.0, IsEngineOn()
                    ? LOCTEXT("HintIgnitionOff", "熄火键 · 食指按压") : LOCTEXT("HintIgnitionOn", "启动键 · 食指按压"));
            }
            Cabin->VisitControls([&](ECarCabinControl Control, const FVector& Position, double Radius)
            {
                switch (Control)
                {
                case ECarCabinControl::DriverWindow:
                    Consider(TEXT("DriverWindow"), Position, Radius + 1.35,
                        LOCTEXT("HintDriverWindow", "驾驶窗 · 按一下升降"));
                    break;
                case ECarCabinControl::PassengerWindow:
                    Consider(TEXT("PassengerWindow"), Position, Radius + 1.35,
                        LOCTEXT("HintPassengerWindow", "副驾窗 · 按一下升降"));
                    break;
                case ECarCabinControl::DriverHandle:
                    if (bParked)
                    {
                        Consider(TEXT("DriverHandle"), Position, Radius + 1.35,
                            LOCTEXT("HintDriverHandle", "驾驶门 · 捏一下开关"));
                    }
                    break;
                case ECarCabinControl::PassengerHandle:
                    if (bParked)
                    {
                        Consider(TEXT("PassengerHandle"), Position, Radius + 1.35,
                            LOCTEXT("HintPassengerHandle", "副驾门 · 捏一下开关"));
                    }
                    break;
                case ECarCabinControl::Horn:
                    Consider(TEXT("Horn"), Position, Radius + 1.35, LOCTEXT("HintHorn", "喇叭 · 食指按压"));
                    break;
                case ECarCabinControl::Headlights:
                    Consider(TEXT("Headlights"), Position, Radius + 1.35, LOCTEXT("HintLights", "前大灯 · 食指按压"));
                    break;
                }
            });
        }
    }
    if (Key != PendingCockpitHint)
    {
        PendingCockpitHint = Key;
        CockpitHintSince = Now;
    }
    const bool bVisible = !Text.IsEmpty() && Now - CockpitHintSince >= 0.32;
    IgnitionMarker->SetVisibility(bVisible);
    IgnitionLeader->SetVisibility(bVisible && bPhysical);
    if (!bVisible)
    {
        return;
    }
    if (!CockpitHint.EqualTo(Text))
    {
        CockpitHint = Text;
        IgnitionMarker->RequestRedraw();
    }
    const FVector TowardEye = (Eye - Anchor).GetSafeNormal();
    const FVector Up = FVector::VectorPlaneProject(FVector::UpVector, TowardEye).GetSafeNormal();
    const FVector LabelPoint = Anchor + TowardEye * (0.075 * WorldToMeters) +
        Up * ((bPhysical ? 0.06 : -0.055) * WorldToMeters);
    IgnitionMarker->SetWorldLocationAndRotation(LabelPoint, (Eye - LabelPoint).Rotation());
    if (bPhysical)
    {
        const FVector Link = LabelPoint - Anchor - Up * (0.012 * WorldToMeters);
        IgnitionLeader->SetWorldLocationAndRotation(Anchor + Link * 0.5, FRotationMatrix::MakeFromZ(Link).Rotator());
        IgnitionLeader->SetWorldScale3D(FVector(WorldToMeters * 0.000023, WorldToMeters * 0.000023, Link.Size() / 100.0));
    }
}

void UCarSpatialConfigurator::StopEngineAudio()
{
    GetWorld()->GetTimerManager().ClearTimer(EngineIdleTimer);
    if (IsValid(EngineIdleAudio))
    {
        EngineIdleAudio->Stop();
        EngineIdleAudio = nullptr;
    }
    if (IsValid(EngineTransitionAudio))
    {
        EngineTransitionAudio->Stop();
        EngineTransitionAudio = nullptr;
    }
    PreviousEngineRPM = 0;
}

#if PLATFORM_ANDROID
void UCarSpatialConfigurator::PlayAudiHorn()
{
    USceneComponent* Source = Vehicle->GetRootComponent();
    if (bMuted || !AudiHornWave || !Source)
    {
        return;
    }
    if (UAudioComponent* Previous = PlayingAudiHorn.Get())
    {
        Previous->Stop();
    }
    // The factory vehicle faces local -X. Attach the horn to the front of the moving car.
    UAudioComponent* Audio = UGameplayStatics::SpawnSoundAttached(AudiHornWave, Source, NAME_None,
        FVector(-205, 0, 54), EAttachLocation::KeepRelativeOffset, true, 1.0f, 1.0f, 0.0f, AudiHornAttenuation);
    PlayingAudiHorn = Audio;
#if !UE_BUILD_SHIPPING
    UE_LOG(LogTemp, Display, TEXT("CarSpatial Audi horn audio playing=%d wave=%s duration=%.3f"),
        Audio && Audio->IsPlaying(), *AudiHornWave->GetName(), AudiHornWave->GetDuration());
#endif
}
#endif

void UCarSpatialConfigurator::PlayIgnitionAudio(bool bRunning)
{
    StopEngineAudio();
    const TCHAR* CuePath = bRunning
        ? TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Engine_Ignition_01_Cue")
        : TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Engine_Shutdown_01_Cue");
    USoundBase* Cue = LoadObject<USoundBase>(nullptr, CuePath);
    if (Cue)
    {
        EngineTransitionAudio = UGameplayStatics::SpawnSoundAttached(Cue, Vehicle->GetRootComponent(),
            NAME_None, GetIgnitionPosition(), EAttachLocation::KeepWorldPosition, true);
    }
    if (bRunning)
    {
        // Keep the delay from the original Car_Audio_Data engine row.
        GetWorld()->GetTimerManager().SetTimer(EngineIdleTimer, this, &UCarSpatialConfigurator::StartEngineIdleAudio, 3.0f, false);
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial engine audio transition running=%d playing=%d"), bRunning, IsValid(EngineTransitionAudio));
}

void UCarSpatialConfigurator::StartEngineIdleAudio()
{
    if (IsValid(Vehicle) && IsEngineOn())
    {
        USoundBase* Cue = LoadObject<USoundBase>(nullptr,
            TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Engine_Idle_Loop_01_Cue"));
        if (Cue)
        {
            EngineIdleAudio = UGameplayStatics::SpawnSoundAttached(Cue, Vehicle->GetRootComponent(),
                NAME_None, GetIgnitionPosition(), EAttachLocation::KeepWorldPosition, true);
        }
        UE_LOG(LogTemp, Display, TEXT("CarSpatial engine audio idle playing=%d"), IsValid(EngineIdleAudio) && EngineIdleAudio->IsPlaying());
    }
}

void UCarSpatialConfigurator::SetVehicleClothActive(bool bActive)
{
#if PLATFORM_ANDROID
    if (!IsValid(Vehicle))
    {
        return;
    }
    if (!bActive && IsRoofAnimating())
    {
        GetWorld()->GetTimerManager().SetTimer(VehicleClothIdleTimer,
            FTimerDelegate::CreateUObject(this, &UCarSpatialConfigurator::SetVehicleClothActive, false), 0.5f, false);
        return;
    }
    int32 ClothMeshes = 0;
    TInlineComponentArray<USkeletalMeshComponent*> SkinnedMeshes(Vehicle);
    for (USkeletalMeshComponent* Component : SkinnedMeshes)
    {
        const USkeletalMesh* Mesh = Component->GetSkeletalMeshAsset();
        if (!Mesh || Mesh->GetMeshClothingAssets().IsEmpty())
        {
            continue;
        }
        if (bActive)
        {
            Component->ResumeClothingSimulation();
            Component->ForceClothNextUpdateTeleport();
        }
        else
        {
            Component->SuspendClothingSimulation();
        }
        ++ClothMeshes;
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial roof cloth active=%d meshes=%d"), bActive, ClothMeshes);
#endif
}

void UCarSpatialConfigurator::SetVehiclePoseTickEnabled(bool bEnabled)
{
#if PLATFORM_ANDROID
    if (!bEnabled && IsRoofAnimating())
    {
        GetWorld()->GetTimerManager().SetTimer(VehiclePoseIdleTimer,
            FTimerDelegate::CreateUObject(this, &UCarSpatialConfigurator::SetVehiclePoseTickEnabled, false), 0.5f, false);
        return;
    }
#endif
    // The driver uses the native instruments and controls. Other views can show the factory engine animation.
    if (!bEnabled && IsEngineOn() && !bDriverSeated)
    {
        return;
    }
    int32 Changed = 0;
    for (const TWeakObjectPtr<USkeletalMeshComponent>& PoseMesh : VehiclePoseMeshes)
    {
        if (USkeletalMeshComponent* Mesh = PoseMesh.Get(); Mesh && Mesh->IsComponentTickEnabled() != bEnabled)
        {
            Mesh->SetComponentTickEnabled(bEnabled);
            ++Changed;
        }
    }
    if (Changed)
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial vehicle pose tick enabled=%d meshes=%d"), bEnabled, Changed);
    }
}

void UCarSpatialConfigurator::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    CloseGuide();
    CloseExplodedView(false);
    StopLiveRearview();
#if PLATFORM_ANDROID
    GetWorld()->GetTimerManager().ClearTimer(RearCompartmentTimer);
    SetRearCompartmentVisible(true);
    if (IConsoleVariable* Queries = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AllowOcclusionQueries")))
    {
        Queries->Unset(ECVF_SetByGameOverride, ExteriorOcclusionTag);
    }
#endif
    StopEngineAudio();
    GetWorld()->GetTimerManager().ClearTimer(DriveRearResetTimer);
    GetWorld()->GetTimerManager().ClearTimer(CrashCardDelayTimer);
    GetWorld()->GetTimerManager().ClearTimer(PrepareDriveRouteTimer);
    if (!VehiclePoseMeshes.IsEmpty())
    {
        GetWorld()->GetTimerManager().ClearTimer(VehiclePoseIdleTimer);
        SetVehiclePoseTickEnabled(true);
    }
    Super::EndPlay(EndPlayReason);
}

void UCarSpatialConfigurator::ActivateCabinControl(ECarCabinControl Control, bool bLower)
{
    switch (Control)
    {
    case ECarCabinControl::DriverHandle:
        RunVehicleAction(0);
        break;
    case ECarCabinControl::PassengerHandle:
        RunVehicleAction(1);
        break;
    case ECarCabinControl::Horn:
        RunVehicleAction(HornActionIndex);
        break;
    case ECarCabinControl::DriverWindow:
    case ECarCabinControl::PassengerWindow:
        if (Cabin->SetWindow(Control == ECarCabinControl::PassengerWindow, bLower))
        {
            Status = bLower ? LOCTEXT("GlassLowering", "车窗正在下降") : LOCTEXT("GlassRaising", "车窗正在升起");
            bRefreshPanels = true;
        }
        break;
    case ECarCabinControl::Headlights:
        Cabin->ToggleHeadlights();
        Status = Cabin->AreHeadlightsOn() ? LOCTEXT("HeadlightsOn", "前大灯已开启") : LOCTEXT("HeadlightsOff", "前大灯已关闭");
        bRefreshPanels = true;
        break;
    }
}

bool UCarSpatialConfigurator::SelectDriveGear(ECarDriveGear Gear)
{
    if (!bDriverSeated || !Drive)
    {
        return false;
    }
    const bool bElectric = Drive->IsElectric();
    if (bElectric)
    {
        Status = LOCTEXT("Yu7DriveUnavailable", "小米 YU7 暂未开放试驾，请切换至奥迪 A5 体验驾驶");
        bRefreshPanels = true;
        return false;
    }
    const bool bAccepted = Drive->Shift(Gear, IsEngineOn(), false);
    if (bAccepted)
    {
        Drive->SetAudiSelectorHint(FText::GetEmpty(), 0.0f);
        if (Drive->ConsumeGearShifted())
        {
            PlayGearShiftAudio();
        }
        Status = Drive->GetGearLabel();
    }
    else
    {
        const FText BlockHint = Drive->IsCrashActive()
            ? LOCTEXT("DriveShiftCrashLocked", "请先处理碰撞提示卡")
            : (!IsEngineOn() ? LOCTEXT("AudiShiftStartHint", "请先点火再挂挡")
                : LOCTEXT("AudiShiftStopHint", "请停稳后再换挡"));
        Drive->SetAudiSelectorHint(BlockHint, 2.5f);
        Status = BlockHint;
    }
    UpdateAudiGearSelector();
    bWristRefresh = true;
    return bAccepted;
}

bool UCarSpatialConfigurator::CanStartYu7EasyDrive() const
{
    return false;
}

bool UCarSpatialConfigurator::StartYu7EasyDrive()
{
    Status = LOCTEXT("Yu7DriveUnavailable", "小米 YU7 暂未开放试驾，请切换至奥迪 A5 体验驾驶");
    bRefreshPanels = true;
    return false;
}

void UCarSpatialConfigurator::SetYu7Power(bool bReady)
{
    bYu7Ready = false;
    if (bReady)
    {
        Status = LOCTEXT("Yu7DriveUnavailable", "小米 YU7 暂未开放试驾，请切换至奥迪 A5 体验驾驶");
        bRefreshPanels = true;
    }
}

void UCarSpatialConfigurator::UpdateYu7Display()
{
    if (!Yu7DriveDisplay)
    {
        return;
    }
    const bool bVisible = OutsideSeat.IsSet() && Drive && Drive->IsElectric();
    if (Yu7DriveDisplay->IsVisible() != bVisible)
    {
        Yu7DriveDisplay->SetVisibility(bVisible);
        NextYu7DisplayUpdate = 0.0;
    }
    const ECollisionEnabled::Type HitTesting = bVisible ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision;
    if (Yu7DriveDisplay->GetCollisionEnabled() != HitTesting)
    {
        Yu7DriveDisplay->SetCollisionEnabled(HitTesting);
    }
    const double Now = GetWorld()->GetRealTimeSeconds();
    if (!bVisible || Now < NextYu7DisplayUpdate)
    {
        return;
    }
    NextYu7DisplayUpdate = Now + 0.5;
    Yu7DisplayText = LOCTEXT("Yu7DrivingLockedBanner", "小米 YU7 暂未开放试驾体验\n请切换至奥迪 A5 进行驾驶体验");
}

void UCarSpatialConfigurator::EndDrive()
{
    ResetDriveSession(GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute()
        ? LOCTEXT("DriveEndedMap", "试驾结束，已返回地图起点") : LOCTEXT("DriveEnded", "试驾结束，已返回展厅"), true);
}

void UCarSpatialConfigurator::RestartDriveAtStart()
{
    ResetDriveSession(LOCTEXT("DriveRestarted", "已回到起点，车辆已熄火"), true);
}

void UCarSpatialConfigurator::ResetDriveSession(const FText& Message, bool bResetTraffic)
{
    if (!Drive || !Vehicle)
    {
        return;
    }
    SetDockToolsOpen(false);
    CloseGuide();
    bArrivalCardDismissed = false;
    HideDriveEventCard();
    FTimerManager& Timers = GetWorld()->GetTimerManager();
    Timers.ClearTimer(PrepareDriveRouteTimer);
#if !UE_BUILD_SHIPPING
    BenchmarkRoute.Reset();
    if (bFastRoadValidation)
    {
        GetWorld()->GetWorldSettings()->SetTimeDilation(1.0f);
        bFastRoadValidation = false;
    }
#endif
    const bool bAudi = !Drive->IsElectric();
    const bool bWasDriving = !Drive->IsParked();
    Drive->ResetSession(OutsideSeat.IsSet() ? GetOwner() : nullptr);
    if (bAudi && IsEngineOn())
    {
        RunVehicleAction(IgnitionActionIndex, true);
    }
    bYu7Ready = bYu7BrakeWasPinched = false;
    StopEngineAudio();
    for (UAudioComponent* Sound : TInlineComponentArray<UAudioComponent*>(Vehicle))
    {
        if (Sound->IsPlaying())
        {
            Sound->Stop();
        }
    }
    GetWorld()->GetSubsystem<UCarInfotainment>()->ResetDriveSession();
    if (Cabin)
    {
        Cabin->ResetDriveSession();
    }
    constexpr uint16 RearMask = (1u << RoofActionIndex) | (1u << TrunkActionIndex);
    OpenVehicleActions &= RearMask;
    bReduceMovingCabinGeometry = bInRoadTunnel = false;
    if (Weather.IsValid())
    {
        Weather->SetTunnelSheltered(false);
    }
    auto* Maps = GetWorld()->GetSubsystem<UCarDriveMap>();
    if (bResetTraffic)
    {
        Maps->ResetTrafficFlow();
    }
    DriveMapPreview = static_cast<int32>(Maps->GetSelected());
    ExitSeat();
    EndMRVehicleGrab();
    CloseWristMenu();
    ShowWristPage(WristHome);
    bPlacingVehicle = false;
    bHandPinched[0] = bHandPinched[1] = true;
    UpdateIgnitionTouch(FXRHandTrackingState{}, FXRHandTrackingState{});
    if (bMixedReality)
    {
        ResetWindowPositions();
        RestoreMRVehiclePose();
    }
    else
    {
        GoToView(0);
    }
    bViewPanelVisible = bWorldPanelsRequested = bDriveMapPanelVisible = bWeatherPanelVisible = bExteriorOptionsVisible = false;
    HiddenExteriorOptions = 0;
    Status = Message;
    bRefreshPanels = true;
    bPanelsReady = false;
    const auto* Trunk = FindFProperty<FBoolProperty>(Vehicle->GetClass(), TEXT("isTrunkOpen"));
    if (bAudi && ((OpenVehicleActions & RearMask) || IsRoofAnimating() ||
        (Trunk && Trunk->GetPropertyValue_InContainer(Vehicle))))
    {
        bResettingDriveRear = true;
        FinishDriveRearReset();
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial drive reset map=%d moving=%d engine=%d parked=%d trip_m=%.1f rear_pending=%d"),
        DriveMapPreview, bWasDriving, IsEngineOn(), Drive->IsParked(), Drive->GetTripKm() * 1000.0f, bResettingDriveRear);
}

void UCarSpatialConfigurator::FinishDriveRearReset()
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (!IsRoofAnimating() && Now >= TrunkResetSettlesAt)
    {
        const auto* Trunk = FindFProperty<FBoolProperty>(Vehicle->GetClass(), TEXT("isTrunkOpen"));
        const FText PreviousStatus = Status;
        bool bCloseAccepted = true;
        if (Trunk && Trunk->GetPropertyValue_InContainer(Vehicle))
        {
            RunVehicleAction(TrunkActionIndex, true);
            bCloseAccepted = !Trunk->GetPropertyValue_InContainer(Vehicle);
            TrunkResetSettlesAt = Now + 3.0;
        }
        else if ((OpenVehicleActions & (1u << RoofActionIndex)) != 0)
        {
            RunVehicleAction(RoofActionIndex, true);
            bCloseAccepted = (OpenVehicleActions & (1u << RoofActionIndex)) == 0;
        }
        else
        {
            bResettingDriveRear = false;
            UE_LOG(LogTemp, Display, TEXT("CarSpatial drive reset rear settled"));
            return;
        }
        Status = PreviousStatus;
        if (!bCloseAccepted)
        {
            bResettingDriveRear = false;
            UE_LOG(LogTemp, Warning, TEXT("CarSpatial drive reset rear close command rejected"));
            return;
        }
    }
    GetWorld()->GetTimerManager().SetTimer(DriveRearResetTimer, this,
        &UCarSpatialConfigurator::FinishDriveRearReset, 0.25f, false);
}

bool UCarSpatialConfigurator::IsYu7Comparison() const
{
    const UCarModelComparison* Comparison = GetWorld()->GetSubsystem<UCarModelComparison>();
    return Comparison && Comparison->IsYu7();
}

void UCarSpatialConfigurator::SelectComparisonModel(bool bShowYu7)
{
    if (!Vehicle || bShowYu7 == IsYu7Comparison() || bResettingDriveRear)
    {
        return;
    }
    if (Drive && !Drive->IsParked())
    {
        Status = LOCTEXT("SwitchModelParked", "请停车挂入 P 挡后切换车型");
        return;
    }
    CloseGuide();
    if (bShowYu7 && IsEngineOn())
    {
        RunVehicleAction(IgnitionActionIndex);
        if (IsEngineOn())
        {
            Status = LOCTEXT("SwitchModelIgnition", "请熄火后切换车型");
            return;
        }
    }
    ExitSeat();
    if (Drive && Drive->HasRoute())
    {
        Drive->ReturnToShowroom(nullptr);
    }
    UCarModelComparison* Comparison = GetWorld()->GetSubsystem<UCarModelComparison>();
    EndMRVehicleGrab();
    if (!Comparison || !Comparison->Show(Vehicle, bShowYu7))
    {
        Status = LOCTEXT("ComparisonUnavailable", "无法载入车型");
        return;
    }
    if (bShowYu7 && !Yu7Drive)
    {
        Yu7Drive = NewObject<UCarVRDrive>(GetOwner());
        Yu7Drive->RegisterComponent();
        Yu7Drive->Initialize(Comparison->GetYu7Actor(), ShowroomTransform, true);
        if (!Yu7Drive->IsRigReady())
        {
            Yu7Drive->DestroyComponent();
            Yu7Drive = nullptr;
            Comparison->Show(Vehicle, false);
            Status = LOCTEXT("Yu7RigUnavailable", "YU7 驾驶组件未就绪");
            return;
        }
        Yu7DriveDisplay->AttachToComponent(Comparison->GetYu7Actor()->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
        const FTransform Model = Comparison->GetYu7ModelTransform();
        Yu7DriveDisplay->SetWorldLocationAndRotation(Model.TransformPosition(FVector(38, 89, 136)),
            Model.TransformVectorNoScale(FVector(0, -1, 0.12)).Rotation());
        Yu7DriveDisplay->SetWorldScale3D(FVector(0.059 / MenuRasterScale));
        Yu7DisplayDefault = Yu7DriveDisplay->GetRelativeTransform();
    }
    if (ExplodedView && ExplodedView->IsOpen())
    {
        ExplodedView->SetModelVisible(!bShowYu7);
        if (ExplodedBadge) { ExplodedBadge->SetVisibility(false); }
    }
    Drive = bShowYu7 ? Yu7Drive : AudiDrive;
    GetWorld()->GetSubsystem<UCarDriveMap>()->SetTrafficPlayer(GetMRVehicle());
    if (Weather.IsValid())
    {
        Weather->SetShadowVehicle(bShowYu7 ? Comparison->GetYu7Actor() : Vehicle.Get());
    }
    if (!bMixedReality)
    {
        if (GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute())
        {
            Drive->AlignAtMapStart();
        }
        GoToView(0);
    }
    else
    {
        RestoreMRVehiclePose();
    }
    ShowWristPage(WristVehicle);
    bWristRefresh = bRefreshPanels = true;
    bCabinPanelsCollapsed = false;
    bVehiclePanelVisible = true;
    bPanelsReady = false;
    Status = bShowYu7 ? LOCTEXT("ModelYu7StaticActive", "小米 YU7 · 暂未开放试驾，请切换至奥迪 A5 体验") : LOCTEXT("ModelAudiActive", "奥迪 A5");
}

void UCarSpatialConfigurator::GoToView(int32 Index)
{
    if (!Vehicle || Index < 0 || Index >= UE_ARRAY_COUNT(Views))
    {
        return;
    }
    SetDockToolsOpen(false);
    CloseGuide();
    bArrivalCardDismissed = false;
    HideDriveEventCard();
    if (Drive && !Drive->IsParked())
    {
        Status = LOCTEXT("ViewParkFirst", "停车并挂入 P 挡后可切换视角");
        return;
    }
    const bool bKeepOpenPanels = bWorldPanelsRequested && bViewPanelVisible;
    const bool bKeepVehiclePanel = bVehiclePanelVisible;
    ResetWindowPositions();
    if (bMixedReality)
    {
        SetMixedReality(false);
    }
    auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
    const FShowroomView& View = Views[Index];
    [[maybe_unused]] const bool bWasDriver = bDriverSeated;
    UpdateWheelMeshDetail(Index == WheelViewIndex);
    if (View.bCabin && !OutsideSeat.IsSet())
    {
        OutsideSeat = Pawn->GetActorTransform();
        CloseWristMenu();
        if (WristPage != WristHome)
        {
            ShowWristPage(WristHome);
        }
        if (!IsYu7Comparison())
        {
            for (UWidgetComponent* Panel : {Panels[3].Get(), Panels[4].Get(), Panels[ViewPanelIndex].Get(), HandMenuEntry.Get()})
            {
                Panel->AttachToComponent(Vehicle->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
            }
        }
    }
    else if (!View.bCabin && OutsideSeat.IsSet())
    {
        ExitSeat();
    }
    FVector ShowroomPosition = View.Position;
#if PLATFORM_ANDROID
    if (Index == 0)
    {
        const FVector Center = ShowroomTransform.GetLocation();
        const FVector Offset = ShowroomPosition - Center;
        // Frame the car more closely while retaining the OpenXR view projection.
        ShowroomPosition = Center + FVector(Offset.X * 0.72, Offset.Y * 0.72, Offset.Z);
    }
#endif
    FVector Position = Vehicle->GetActorTransform().TransformPosition(ShowroomTransform.InverseTransformPosition(ShowroomPosition));
    // The showroom origin sits ahead of the car's midpoint. Aim the side shot at the body and the close-up at the wheel hub.
    const FVector Focus = Index == WheelViewIndex ? FVector(89, 20.49, 32.1) : FVector(0, -117, 70);
    const FVector Heading = View.bCabin ? -Vehicle->GetActorForwardVector() :
        Vehicle->GetActorTransform().TransformPosition(ShowroomTransform.InverseTransformPosition(Focus)) - Position;
    FRotator ViewRotation = Heading.Rotation();
    const UCarModelComparison* Comparison = GetWorld()->GetSubsystem<UCarModelComparison>();
    const bool bYu7View = Comparison && Comparison->GetYu7View(Index, Position, ViewRotation);
    if (Drive)
    {
        Drive->ResetAudiSelector();
    }
    ResetCockpitTouch();
    Pawn->PositionView(Position, ViewRotation.Yaw, View.bCabin || !bYu7View);
    if (View.bCabin && !bYu7View)
    {
        UpdateCabinMeshDetail();
        ApplyCabinMaterials();
        SetCabinLighting(true);
    }
    bDriverSeated = Index == DriverViewIndex;
    if (bYu7View && !bDriverSeated)
    {
        bYu7Ready = false;
    }
    UpdateYu7Display();
    UpdateAudiGearSelector();
    UpdateDriveEventCard();
    UpdateExteriorOcclusion();
#if PLATFORM_ANDROID
    if (!bYu7View && View.bCabin && bWasDriver != bDriverSeated && IsEngineOn())
    {
        if (bDriverSeated)
        {
            GetWorld()->GetTimerManager().SetTimer(VehiclePoseIdleTimer,
                FTimerDelegate::CreateUObject(this, &UCarSpatialConfigurator::SetVehiclePoseTickEnabled, false), 15.0f, false);
            GetWorld()->GetTimerManager().SetTimer(PrepareDriveRouteTimer,
                FTimerDelegate::CreateUObject(Drive.Get(), &UCarVRDrive::PrepareRoute), 1.5f, false);
        }
        else
        {
            SetVehiclePoseTickEnabled(true);
        }
    }
#endif
    bWristRefresh = true;
    bCabinPanelsCollapsed = View.bCabin && !bKeepOpenPanels;
    GalleryViewIndex = Index;
    ApplyRenderProfile();
    bExteriorOptionsVisible = IsAudiWheelView();
    HiddenExteriorOptions = 0;
    bVehiclePanelVisible = bKeepOpenPanels ? bKeepVehiclePanel : !View.bCabin && !IsAudiWheelView() && !IsExplodedViewOpen();
    bWeatherPanelVisible = false;
    bDriveMapPanelVisible = false;
    Status = View.Label;
    bRefreshPanels = true;
    bPanelsReady = false;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial view=%s target=%s model=%s"), View.Id, *Position.ToString(),
        bYu7View ? TEXT("yu7") : TEXT("a5"));
}

void UCarSpatialConfigurator::ExitSeat()
{
    if (Drive && !Drive->IsParked())
    {
        Status = LOCTEXT("ExitParkFirst", "停车并挂入 P 挡后可下车");
        return;
    }
    bDriverSeated = false;
    if (Drive)
    {
        Drive->ResetAudiSelector();
    }
    const bool bYu7 = Drive && Drive->IsElectric();
    if (bYu7)
    {
        bYu7Ready = false;
        UpdateYu7Display();
    }
    HideDriveEventCard();
    UpdateAudiGearSelector();
    bWristRefresh = true;
    if (OutsideSeat.IsSet())
    {
        ResetWindowPositions();
        if (!IsYu7Comparison())
        {
            for (UWidgetComponent* Panel : {Panels[3].Get(), Panels[4].Get(), Panels[ViewPanelIndex].Get(), HandMenuEntry.Get()})
            {
                Panel->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
            }
        }
        ResetCockpitTouch();
#if PLATFORM_ANDROID
        if (IsEngineOn())
        {
            SetVehiclePoseTickEnabled(true);
        }
#endif
        const AActor* ActiveCar = bYu7 ? GetWorld()->GetSubsystem<UCarModelComparison>()->GetYu7Actor() : Vehicle.Get();
        const FTransform Return = Drive && Drive->HasRoute()
            ? OutsideSeat->GetRelativeTransform(ShowroomTransform) * ActiveCar->GetActorTransform() : *OutsideSeat;
        GetOwner()->SetActorTransform(Return, false, nullptr, ETeleportType::TeleportPhysics);
        OutsideSeat.Reset();
        bCabinInteriorVisible = false;
        UpdateExteriorOcclusion();
        ApplyRenderProfile();
        SetCabinLighting(false);
        RestoreCabinMaterials();
        UpdateCabinMeshDetail();
        bCabinPanelsCollapsed = false;
        GalleryViewIndex = INDEX_NONE;
        bPanelsReady = false;
        bRefreshPanels = true;
        Status = LOCTEXT("Outside", "已退出座位");
        UE_LOG(LogTemp, Display, TEXT("CarSpatial exited seat at %s"), *GetOwner()->GetActorLocation().ToString());
    }
}

void UCarSpatialConfigurator::SetCabinLighting(bool bEnabled)
{
#if PLATFORM_ANDROID
    const bool bMaterialBounce = CabinPoseParameters && !CabinMaterialSlots.IsEmpty();
    if (bEnabled && !bMaterialBounce && CabinLights.IsEmpty() && Vehicle && Vehicle->GetRootComponent())
    {
        struct FCabinFill
        {
            FName Name;
            FVector ShowroomPosition;
            float Radius;
            FLinearColor Color;
            float Specular;
        };
        const FCabinFill Fills[] = {
            {TEXT("CabinDashFill"), FVector(20, -82, 142), 127.0f, FLinearColor(1.0f, 0.97f, 0.91f), 0.32f},
            {TEXT("CabinBounceFill"), FVector(0, -124, 148), 115.0f, FLinearColor(0.91f, 0.95f, 1.0f), 0.06f},
        };
        static_assert(UE_ARRAY_COUNT(Fills) == UE_ARRAY_COUNT(CabinFillIntensities));
        for (const FCabinFill& Fill : Fills)
        {
            UPointLightComponent* Light = NewObject<UPointLightComponent>(Vehicle, Fill.Name);
            Light->SetupAttachment(Vehicle->GetRootComponent());
            Light->SetRelativeLocation(ShowroomTransform.InverseTransformPosition(Fill.ShowroomPosition));
            Light->SetMobility(EComponentMobility::Movable);
            Light->SetCastShadows(false);
            Light->SetUseInverseSquaredFalloff(false);
            Light->SetIntensityUnits(ELightUnits::Unitless);
            Light->SetLightFalloffExponent(2.0f);
            Light->SetAttenuationRadius(Fill.Radius);
            Light->SetIntensity(0.0f);
            Light->SetLightColor(Fill.Color);
            Light->SetSpecularScale(Fill.Specular);
            Light->SetVisibility(false);
            Light->RegisterComponent();
            CabinLights.Add(Light);
        }
    }
    for (int32 Index = 0; Index < CabinLights.Num(); ++Index)
    {
        CabinLights[Index]->SetVisibility(bEnabled && !bMaterialBounce && (Index != 0 || CabinMaterialSlots.IsEmpty()));
    }
    if (bEnabled)
    {
        UpdateCabinLighting();
        UpdateCabinLightPose();
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin fill enabled=%d lights=%d material_bounce=%d"),
        bEnabled, CabinLights.Num(), bMaterialBounce);
#endif
}

void UCarSpatialConfigurator::UpdateCabinMeshDetail()
{
#if PLATFORM_ANDROID
    int32 Count = 0;
    for (const auto& Pair : CabinOriginalMeshes)
    {
        const auto* Mobile = MobileMeshes.Find(Pair.Value);
        // Keep center console & dash trim at full detail while seated across P/R/N/D so cabin lighting & console backlighting stay intact.
        const bool bFullDetail = OutsideSeat.IsSet();
        UStaticMesh* Desired = bFullDetail ? Pair.Value.Get() : (Mobile ? Mobile->Get() : nullptr);
        if (Desired && Pair.Key->GetStaticMesh() != Desired)
        {
            Count += Pair.Key->SetStaticMesh(Desired) ? 1 : 0;
        }
    }
    if (Count > 0 && OutsideSeat.IsSet())
    {
        ApplyCabinMaterials();
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin mesh detail=%d reduced_driving_trim=%d changed=%d"),
        OutsideSeat.IsSet(), bReduceMovingCabinGeometry, Count);
#endif
}

void UCarSpatialConfigurator::UpdateWheelMeshDetail(bool bCloseup)
{
#if PLATFORM_ANDROID
    if (bCloseup == bWheelCloseup)
    {
        return;
    }
    bWheelCloseup = bCloseup;
    int32 Changed = 0;
    for (const auto& Pair : WheelOriginalMeshes)
    {
        const auto* Mobile = MobileMeshes.Find(Pair.Value);
        UStaticMesh* Desired = bCloseup ? Pair.Value.Get() : (Mobile ? Mobile->Get() : nullptr);
        if (Desired && Pair.Key->GetStaticMesh() != Desired)
        {
            Changed += Pair.Key->SetStaticMesh(Desired) ? 1 : 0;
        }
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial wheel closeup=%d changed=%d"), bCloseup, Changed);
#endif
}

void UCarSpatialConfigurator::ApplyWheelFinishes()
{
#if PLATFORM_ANDROID
    if (!Vehicle || !WheelMaterialSlots.IsEmpty())
    {
        return;
    }
    UMaterialInterface* Alloy = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/M_PicoWheelAlloy.M_PicoWheelAlloy"));
    if (!Alloy)
    {
        return;
    }
    for (UStaticMeshComponent* Part : TInlineComponentArray<UStaticMeshComponent*>(Vehicle))
    {
        if (!Part->GetStaticMesh() || !Part->GetStaticMesh()->GetName().StartsWith(TEXT("SM_Rim")))
        {
            continue;
        }
        for (int32 Index = 0; Index < Part->GetNumMaterials(); ++Index)
        {
            UMaterialInterface* Material = Part->GetMaterial(Index);
            const UMaterialInstanceDynamic* Dynamic = Cast<UMaterialInstanceDynamic>(Material);
            const UMaterialInterface* Base = Dynamic ? Dynamic->Parent.Get() : Material;
            const FName Finish = Base ? Base->GetFName() : NAME_None;
            FLinearColor Tint;
            if (Finish == TEXT("MI_Metal_Frosted_Reflective"))
            {
                Tint = FLinearColor(0.43f, 0.45f, 0.49f);
            }
            else if (Finish == TEXT("MI_Metal_Chrome_02"))
            {
                Tint = FLinearColor(0.55f, 0.57f, 0.60f);
            }
            else if (Finish == TEXT("MI_Metal_Frosted"))
            {
                Tint = FLinearColor(0.20f, 0.21f, 0.235f);
            }
            else
            {
                continue;
            }
            TObjectPtr<UMaterialInstanceDynamic>& Mobile = WheelFinishCache.FindOrAdd(Finish);
            if (!Mobile)
            {
                Mobile = UMaterialInstanceDynamic::Create(Alloy, this);
                Mobile->SetVectorParameterValue(TEXT("Alloy Tint"), Tint);
            }
            Part->SetMaterial(Index, Mobile.Get());
            WheelMaterialSlots.Add({Part, Material, Mobile.Get(), Index});
        }
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial wheel alloy material slots=%d"), WheelMaterialSlots.Num());
#endif
}

void UCarSpatialConfigurator::RestoreWheelFinishes()
{
    for (const FCarMaterialSlot& Slot : WheelMaterialSlots)
    {
        if (IsValid(Slot.Component) && Slot.Component->GetMaterial(Slot.Index) == Slot.Applied)
        {
            Slot.Component->SetMaterial(Slot.Index, Slot.Original);
        }
    }
    WheelMaterialSlots.Reset();
}

void UCarSpatialConfigurator::UpdateCabinLighting()
{
#if PLATFORM_ANDROID
    const ACarPicoWeather* ShowroomWeather = Weather.Get();
    const float Daylight = bInRoadTunnel ? .08f : (ShowroomWeather ? ShowroomWeather->GetCabinDaylight() : 1.0f);
    const float Scale = FMath::Lerp(1.62f, 2.65f, FMath::Clamp(Daylight, 0.0f, 1.0f));
    if (!FMath::IsNearlyEqual(Scale, CabinLightScale, 0.01f))
    {
        CabinLightScale = Scale;
        if (Cabin)
        {
            Cabin->SetDialDaylight(Daylight);
        }
        for (int32 Index = 0; Index < CabinLights.Num(); ++Index)
        {
            CabinLights[Index]->SetIntensity(CabinFillIntensities[Index] * Scale);
        }
        for (const auto& Entry : CabinMaterialCache)
        {
            if (Entry.Value)
            {
                Entry.Value->SetScalarParameterValue(TEXT("Daylight"), Daylight);
            }
        }
    }
#endif
}

void UCarSpatialConfigurator::UpdateCabinLightPose()
{
#if PLATFORM_ANDROID
    if (!CabinPoseParameters || !Vehicle || CabinMaterialSlots.IsEmpty())
    {
        return;
    }
    const FVector Origin = Vehicle->GetActorLocation();
    const FVector Forward = -Vehicle->GetActorForwardVector();
    if (!Origin.Equals(CabinLightOrigin, 0.5))
    {
        CabinLightOrigin = Origin;
        CabinPoseParameters->SetVectorParameterValue(TEXT("CabinOrigin"), FLinearColor(Origin.X, Origin.Y, Origin.Z, 0.0f));
    }
    if (!Forward.Equals(CabinLightForward, 0.001))
    {
        CabinLightForward = Forward;
        CabinPoseParameters->SetVectorParameterValue(TEXT("CabinForward"), FLinearColor(Forward.X, Forward.Y, Forward.Z, 0.0f));
    }
#endif
}

void UCarSpatialConfigurator::ApplyCabinMaterials()
{
    if (!Vehicle || IsYu7Comparison())
    {
        return;
    }
    RestoreCabinMaterials();
#if PLATFORM_ANDROID
    if (!CabinPoseParameters)
    {
        if (auto* Collection = LoadObject<UMaterialParameterCollection>(nullptr,
            TEXT("/Game/CarConfigurator/VRCabin/MPC_PicoCabinPose.MPC_PicoCabinPose")))
        {
            CabinPoseParameters = GetWorld()->GetParameterCollectionInstance(Collection);
        }
    }
    const ACarPicoWeather* ShowroomWeather = Weather.Get();
    const float Daylight = ShowroomWeather ? ShowroomWeather->GetCabinDaylight() : 1.0f;
#endif
    TInlineComponentArray<UStaticMeshComponent*> Meshes(Vehicle);
    for (UStaticMeshComponent* Component : Meshes)
    {
        const UStaticMesh* Mesh = Component->GetStaticMesh();
        if (!Mesh)
        {
            continue;
        }
        const FName Part = Mesh->GetFName();
#if PLATFORM_ANDROID
        const FString PartName = Part.ToString();
        if (Part != TEXT("SM_Dashmain") && Part != TEXT("SM_Dashcenter") && Part != TEXT("SM_Infoscreen") &&
            Part != TEXT("SM_Sidevent") && Part != TEXT("SM_Doorpanelintleft") && Part != TEXT("SM_Doorinterioraright") &&
            Part != TEXT("SM_Steeringwheel") && Part != TEXT("SM_Rvmirrormount") &&
            Part != TEXT("SM_Centerconsolecontrol") && Part != TEXT("SM_Centerconsoleside") &&
            Part != TEXT("SM_Leftpanelint") && Part != TEXT("SM_Rightpanelint") &&
            Part != TEXT("SM_Heatingcontrol") && Part != TEXT("SM_Doorcontrolsintleft") &&
            Part != TEXT("SM_Gaugebezel") && Part != TEXT("SM_Rearviewmirror") &&
            Part != TEXT("SM_Mirrorleft") && Part != TEXT("SM_Mirrorright") &&
            Part != TEXT("SM_Winshieldintpanel") &&
            !PartName.StartsWith(TEXT("SM_Seatfront")) && !PartName.StartsWith(TEXT("SM_Seatrear")))
        {
            continue;
        }
#endif
        const EMirror Mirror = Part == TEXT("SM_Rearviewmirror") ? EMirror::Center :
            Part == TEXT("SM_Mirrorleft") ? EMirror::Left : Part == TEXT("SM_Mirrorright") ? EMirror::Right : EMirror::Count;
#if !PLATFORM_ANDROID
        if (Mirror == EMirror::Count) { continue; }
#endif
        for (int32 Index = 0; Index < Component->GetNumMaterials(); ++Index)
        {
            UMaterialInterface* Original = Component->GetMaterial(Index);
            const UMaterialInstanceDynamic* Existing = Cast<UMaterialInstanceDynamic>(Original);
            const UMaterialInterface* Asset = Existing ? Existing->Parent.Get() : Original;
            if (!Asset)
            {
                continue;
            }
            const FName Name = Asset->GetFName();
            bool bLiveMirror = Mirror != EMirror::Count && Name == TEXT("MI_Miror");
#if PLATFORM_ANDROID && !UE_BUILD_SHIPPING
            bLiveMirror &= CVarLiveRearview.GetValueOnGameThread() != 0;
#endif
            UMaterialInstanceDynamic* Mobile = bLiveMirror ? CreateLiveRearview(Mirror, *Component) : nullptr;
#if PLATFORM_ANDROID
            if (!Mobile)
            {
                if (!CabinMaterialCache.Contains(Name))
                {
                    const FString Package = TEXT("/Game/CarConfigurator/VRCabin/") + Name.ToString();
                    UMaterialInterface* Replacement = FPackageName::DoesPackageExist(Package)
                        ? LoadObject<UMaterialInterface>(nullptr, *(Package + TEXT(".") + Name.ToString()))
                        : nullptr;
                    CabinMaterialCache.Add(Name, Replacement ? UMaterialInstanceDynamic::Create(Replacement, this) : nullptr);
                }
                Mobile = CabinMaterialCache.FindChecked(Name);
            }
            if (!Mobile) { continue; }
            Mobile->SetScalarParameterValue(TEXT("Daylight"), Daylight);
            if (Name == TEXT("MI_Plastic_Glossy") || Name == TEXT("MI_Plastic_Glossy_Infotainment"))
            {
                Mobile->SetScalarParameterValue(TEXT("Roughness Min"), 0.28f);
                Mobile->SetScalarParameterValue(TEXT("Roughness Max"), 0.42f);
                Mobile->SetScalarParameterValue(TEXT("Clear Coat Amount"), 0.08f);
            }
#else
            if (!Mobile) { continue; }
#endif
            Component->SetMaterial(Index, Mobile);
            CabinMaterialSlots.Add({Component, Original, Mobile, Index});
        }
    }
#if PLATFORM_ANDROID
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin look slots=%d daylight=%.2f"), CabinMaterialSlots.Num(), Daylight);
#endif
}

void UCarSpatialConfigurator::RestoreCabinMaterials()
{
    StopLiveRearview();
    for (const FCarMaterialSlot& Slot : CabinMaterialSlots)
    {
        if (Slot.Component && Slot.Component->GetMaterial(Slot.Index) == Slot.Applied)
        {
            Slot.Component->SetMaterial(Slot.Index, Slot.Original);
        }
    }
    CabinMaterialSlots.Reset();
}

UMaterialInstanceDynamic* UCarSpatialConfigurator::CreateLiveRearview(EMirror Mirror, UStaticMeshComponent& Face)
{
    auto* Material = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRCabin/M_CabinMirrorFeed.M_CabinMirrorFeed"));
    if (!Material) { return nullptr; }
    const bool bCenter = Mirror == EMirror::Center;
    const FBoxSphereBounds Bounds = Face.GetStaticMesh()->GetBounds();
    auto* Capture = NewObject<USceneCaptureComponent2D>(Vehicle);
    auto* Target = NewObject<UTextureRenderTarget2D>(Capture);
#if PLATFORM_ANDROID
    Target->RenderTargetFormat = RTF_RGBA8;
    Capture->CaptureSource = SCS_FinalColorLDR;
#else
    Target->RenderTargetFormat = RTF_RGBA16f;
    Capture->CaptureSource = SCS_SceneColorHDR;
#endif
    Target->InitAutoFormat(bCenter ? 384 : 256, bCenter ? 140 : 168);
    Capture->TextureTarget = Target;
    Capture->FOVAngle = bCenter ? 66.0f : 58.0f;
    Capture->bCaptureEveryFrame = false;
    Capture->bCaptureOnMovement = false;
    Capture->LODDistanceFactor = 3.0f;
    Capture->ShowFlags.SetDynamicShadows(false);
    Capture->ShowFlags.SetPostProcessing(false);
    Capture->ShowFlags.SetTranslucency(false);
    Capture->ShowFlags.SetDecals(false);
    Capture->HideActorComponents(Vehicle);
    Capture->HideActorComponents(GetOwner(), true);
    if (auto* WeatherActor = Weather.Get()) { Capture->HideActorComponents(WeatherActor); }

    if (bCenter)
    {
        Capture->SetupAttachment(Vehicle->GetRootComponent());
        Capture->SetRelativeLocationAndRotation(FVector(286, 0, 88), FRotator(-7, 0, 0));
    }
    else
    {
        Capture->SetupAttachment(&Face);
        Capture->SetRelativeLocationAndRotation(Bounds.Origin, FRotator(-6, Mirror == EMirror::Left ? 19 : -19, 0));
    }
    Vehicle->AddInstanceComponent(Capture);
    Capture->RegisterComponent();
    FMirrorView& View = MirrorViews[static_cast<int32>(Mirror)];
    View.Capture = Capture;

    auto* Instance = UMaterialInstanceDynamic::Create(Material, this);
    Instance->SetTextureParameterValue(TEXT("Rearview Capture"), Target);
    Instance->SetVectorParameterValue(TEXT("Mirror Rect"), FLinearColor(Bounds.Origin.Y, Bounds.Origin.Z,
        0.5 / Bounds.BoxExtent.Y, -0.5 / Bounds.BoxExtent.Z));
    if (!GetWorld()->GetTimerManager().IsTimerActive(RearviewCaptureTimer))
    {
        FTimerManagerTimerParameters Params;
        Params.bLoop = true;
        Params.bMaxOncePerFrame = true;
        GetWorld()->GetTimerManager().SetTimer(RearviewCaptureTimer, this,
            &UCarSpatialConfigurator::UpdateLiveRearview, 1.0f / 18.0f, Params);
    }
    return Instance;
}

void UCarSpatialConfigurator::UpdateLiveRearview()
{
    // Spread the three views across frames. Each mirror also refreshes stationary traffic.
    FMirrorView& View = MirrorViews[NextMirror];
    NextMirror = (NextMirror + 1) % UE_ARRAY_COUNT(MirrorViews);
    auto* Capture = View.Capture.Get();
    if (!Capture) { return; }
    const double Now = GetWorld()->GetTimeSeconds();
    const FTransform Pose = Capture->GetComponentTransform();
    if (View.LastTime >= 0.0 && Now - View.LastTime < 1.0 &&
        Pose.GetLocation().Equals(View.LastPose.GetLocation(), 3.0) &&
        Pose.GetRotation().AngularDistance(View.LastPose.GetRotation()) < FMath::DegreesToRadians(0.25))
    {
        return;
    }
    Capture->CaptureScene();
    View.LastPose = Pose;
    View.LastTime = Now;
#if !UE_BUILD_SHIPPING
    ++View.Frames;
#endif
}

void UCarSpatialConfigurator::StopLiveRearview()
{
    if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(RearviewCaptureTimer); }
    for (FMirrorView& View : MirrorViews)
    {
        if (auto* Capture = View.Capture.Get())
        {
            if (AActor* Owner = Capture->GetOwner()) { Owner->RemoveInstanceComponent(Capture); }
            Capture->DestroyComponent();
        }
        View = {};
    }
    NextMirror = 0;
}

bool UCarSpatialConfigurator::CanMoveTo(const FVector& From, const FVector& To) const
{
    if (!Vehicle)
    {
        return false;
    }
    const auto Transform = Vehicle->GetActorTransform();
    const auto End = Transform.InverseTransformPosition(To);
    if (FVector2D(End).SizeSquared() > FMath::Square(1125.0))
    {
        return false;
    }
    const auto InCar = [](const FVector& Point)
    {
        return Point.X > -195 && Point.X < 366 && FMath::Abs(Point.Y) < 109;
    };
    return !InCar(End) || InCar(Transform.InverseTransformPosition(From));
}

bool UCarSpatialConfigurator::Select(int32 Group, int32 Index)
{
    if (IsYu7Comparison())
    {
        return false;
    }
    UVariantSet* Set = Variants ? Variants->GetVariantSet(Group) : nullptr;
    UVariant* Variant = Set ? Set->GetVariant(Index) : nullptr;
    if (!Variant || !Current.Options.IsValidIndex(Group))
    {
        return false;
    }
    const bool bResolved = Variant->GetBindings().ContainsByPredicate([](const UVariantObjectBinding* Binding)
    {
        return Binding && Binding->GetObject() && !Binding->GetCapturedProperties().IsEmpty();
    });
    if (!bResolved)
    {
        Status = LOCTEXT("Unbound", "此选项不可用。");
        return false;
    }
    RestoreCabinMaterials();
    RestoreWheelFinishes();
    bool bApplied = false;
    const auto Apply = [&]
    {
        Variant->SwitchOn();
        bApplied = MatchesResolvedCaptures(*Variant);
    };
    if (Cabin)
    {
        Cabin->WithFactoryDoorAttachments(Apply);
    }
    else
    {
        Apply();
    }
    if (bApplied)
    {
        Current.Options[Group] = Index;
        Status = VariantName(Variant, Index);
        for (UWidgetComponent* Panel : Panels)
        {
            if (Panel->IsVisible())
            {
                Panel->RequestRedraw();
            }
        }
        if (Vehicle)
        {
            ApplyMobileMeshes(*Vehicle);
        }
    }
    else
    {
        Status = LOCTEXT("ApplyFailed", "无法应用此选项。");
    }
    ApplyWheelFinishes();
    if (OutsideSeat.IsSet())
    {
        ApplyCabinMaterials();
        SetCabinLighting(true);
    }
    if (IsExplodedViewOpen()) { ExplodedView->RefreshAppearance(); }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial option %s / %s applied=%d"), *Set->GetDisplayText().ToString(), *Variant->GetDisplayText().ToString(), bApplied);
    return bApplied;
}

void UCarSpatialConfigurator::SavePreset()
{
    if (Current.Options.Contains(INDEX_NONE))
    {
        Status = LOCTEXT("UnresolvedPreset", "请先选好各项配置。");
        return;
    }
    const auto Previous = Saved->Presets;
    Saved->Presets.RemoveAll([this](const FCarSpatialSelection& Preset) { return Preset.Options == Current.Options; });
    Saved->Presets.Insert(Current, 0);
    Saved->Presets.SetNum(FMath::Min(3, Saved->Presets.Num()));
    if (!UGameplayStatics::SaveGameToSlot(Saved, SaveSlot, 0))
    {
        Saved->Presets = Previous;
        Status = LOCTEXT("SaveFailed", "保存方案失败。");
        return;
    }
    Status = LOCTEXT("SavedStatus", "方案已保存");
    bRefreshPanels = true;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial saved configuration; count=%d"), Saved->Presets.Num());
}

void UCarSpatialConfigurator::RestorePreset(int32 Index)
{
    if (!Saved->Presets.IsValidIndex(Index))
    {
        return;
    }
    const auto& Options = Saved->Presets[Index].Options;
    bool bRestored = Options.Num() == Current.Options.Num();
    for (int32 Group : {0, 1, 2, 4, 3})
    {
        bRestored = Options.IsValidIndex(Group) && Select(Group, Options[Group]) && bRestored;
    }
    Status = bRestored ? LOCTEXT("Restored", "方案已恢复") : LOCTEXT("RestoreFailed", "部分配置无法恢复。");
    UE_LOG(LogTemp, Display, TEXT("CarSpatial restore slot %d applied=%d"), Index, bRestored);
}

bool UCarSpatialConfigurator::IsAudiXRCockpit() const
{
    return OutsideSeat.IsSet() && !IsYu7Comparison() &&
        (PLATFORM_ANDROID || UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled());
}

bool UCarSpatialConfigurator::UsesAudiCockpitTouch() const
{
    return CVarAudiCockpitDirectTouch.GetValueOnGameThread() && IsAudiXRCockpit();
}

void UCarSpatialConfigurator::ResetCockpitTouch()
{
    for (auto& Finger : CockpitFingers)
    {
        Finger = {};
    }
    Pointer->SetCustomHitResult(FHitResult());
}

void UCarSpatialConfigurator::UpdateCockpitTouch(const FXRHandTrackingState& Left, const FXRHandTrackingState& Right)
{
    const FXRHandTrackingState* Hands[] = {&Left, &Right};
    UWidgetComponent* Targets[] = {HandMenuEntry, Panels[3], Panels[4], Panels[ViewPanelIndex],
        AudiGearSelector, DriveEventCard,
        GetWorld()->GetSubsystem<UCarInfotainment>()->GetPoweredScreen()};
    const FTransform CarPose = Vehicle->GetActorTransform();
    const double Units = GetWorld()->GetWorldSettings()->WorldToMeters;
    const double PressDepth = 0.0045 * Units;
    const double ReleaseDepth = 0.016 * Units;
    FHitResult Hover;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Hands); ++Index)
    {
        FCockpitFinger& Finger = CockpitFingers[Index];
        const FXRHandTrackingState& Hand = *Hands[Index];
        if (!IsHandTracked(Hand) || bHandPinched[Index] || Hand.HandKeyLocations[IndexTip].ContainsNaN())
        {
            Finger = {};
            continue;
        }

        const FVector Tip = Hand.HandKeyLocations[IndexTip];
        const FVector Previous = Finger.PreviousTipInCar ? CarPose.TransformPosition(*Finger.PreviousTipInCar) : Tip;
        Finger.PreviousTipInCar = CarPose.InverseTransformPosition(Tip);
        if (FVector::DistSquared(Previous, Tip) > FMath::Square(0.14 * Units))
        {
            // A tracking jump or recenter is not a press.
            Finger.ArmedPanels = 0;
            continue;
        }

        FHitResult Contact;
        double FirstContact = 2.0;
        for (int32 Target = 0; Target < UE_ARRAY_COUNT(Targets); ++Target)
        {
            UWidgetComponent* Panel = Targets[Target];
            const uint8 PanelMask = 1 << Target;
            if (!Panel || !Panel->IsVisible() || Panel->bHiddenInGame || Panel->GetCurrentDrawSize().GetMin() <= 0.0)
            {
                Finger.ArmedPanels &= ~PanelMask;
                continue;
            }
            const FVector Normal = Panel->GetForwardVector();
            const FVector Center = Panel->GetComponentLocation();
            const double Depth = FVector::DotProduct(Tip - Center, Normal);
            const double PreviousDepth = FVector::DotProduct(Previous - Center, Normal);
            const FVector2D DrawSize = Panel->GetCurrentDrawSize();
            const FVector PanelScale = Panel->GetComponentScale();
            const double ApproachPadding = 0.02 * Units;
            const FVector2D Margin(ApproachPadding / PanelScale.Y, ApproachPadding / PanelScale.Z);
            FVector2D Pixel;
            Panel->GetLocalHitLocation(Tip, Pixel);
            const bool bNearPanel = Pixel.X >= -Margin.X && Pixel.Y >= -Margin.Y &&
                Pixel.X < DrawSize.X + Margin.X && Pixel.Y < DrawSize.Y + Margin.Y;

            if (Depth >= ReleaseDepth && bNearPanel)
            {
                Finger.ArmedPanels |= PanelMask;
            }
            else if (!bNearPanel)
            {
                Finger.ArmedPanels &= ~PanelMask;
            }
            if (Finger.PressedPanel.Get() == Panel && Depth >= ReleaseDepth)
            {
                Finger.PressedPanel.Reset();
            }

            const bool bCrossed = Depth <= PressDepth && PreviousDepth > PressDepth;
            const bool bArmed = (Finger.ArmedPanels & PanelMask) != 0;
            if (bCrossed)
            {
                Finger.ArmedPanels &= ~PanelMask;
            }
            const bool bHeldHere = Finger.PressedPanel.Get() == Panel && Depth >= -0.013 * Units && Depth < ReleaseDepth;
            const bool bNewPress = bCrossed && bArmed && !Finger.PressedPanel.IsValid() && Depth >= -0.05 * Units;
            if (!bHeldHere && !bNewPress)
            {
                continue;
            }
            const double Fraction = bNewPress ? (PreviousDepth - PressDepth) / (PreviousDepth - Depth) : 1.0;
            const FVector Point = bNewPress ? FMath::Lerp(Previous, Tip, Fraction) - Normal * PressDepth : Tip - Normal * Depth;
            Panel->GetLocalHitLocation(Point, Pixel);
            if (Pixel.X < 0.0 || Pixel.Y < 0.0 || Pixel.X >= DrawSize.X || Pixel.Y >= DrawSize.Y)
            {
                continue;
            }

            FHitResult Hit;
            Hit.Component = Panel;
            Hit.bBlockingHit = true;
            Hit.Location = Hit.ImpactPoint = Point;
            Hit.TraceStart = Previous;
            Hit.TraceEnd = Point;
            Hit.Distance = FVector::Dist(Previous, Point);
            if (bNewPress && Fraction < FirstContact)
            {
                FirstContact = Fraction;
                Contact = Hit;
            }
            else if (bHeldHere)
            {
                Hover = Hit;
            }
        }

        if (UWidgetComponent* Panel = Cast<UWidgetComponent>(Contact.GetComponent()))
        {
            Pointer->SetCustomHitResult(Contact);
            Pointer->TickComponent(0, LEVELTICK_All, &Pointer->PrimaryComponentTick);
            if (Pointer->IsOverInteractableWidget())
            {
                Finger.PressedPanel = Panel;
#if !UE_BUILD_SHIPPING
                ++CockpitTouchClicks;
#endif
                UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit touch panel=%s hand=%s"), *Panel->GetName(), Index ? TEXT("right") : TEXT("left"));
                ClickSpatialWidget(*Pointer, Contact);
                return;
            }
        }
    }
    Pointer->SetCustomHitResult(Hover);
}

bool UCarSpatialConfigurator::GetAim(FVector& Origin, FVector& Direction) const
{
    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    Origin = Camera->GetComponentLocation();
    Direction = Camera->GetForwardVector();
    if (UsesAudiCockpitTouch())
    {
        return false;
    }
    FEyeTrackerGazeData Gaze;
    if (GEngine->EyeTrackingDevice.IsValid() && GEngine->EyeTrackingDevice->GetEyeTrackerGazeData(Gaze) &&
        !Gaze.GazeOrigin.ContainsNaN() && !Gaze.GazeDirection.ContainsNaN() && !Gaze.GazeDirection.IsNearlyZero())
    {
        Origin = Gaze.GazeOrigin;
        Direction = Gaze.GazeDirection.GetSafeNormal();
        return true;
    }
    return false;
}

void UCarSpatialConfigurator::Confirm()
{
    if (UsesAudiCockpitTouch())
    {
        return;
    }
    FVector Origin = GetOwner()->GetActorLocation();
    FVector Direction = GetOwner()->GetActorForwardVector();
    GetAim(Origin, Direction);
    ConfirmPointer(Pointer, Origin, Direction);
}

bool UCarSpatialConfigurator::GetPointerRay(FVector& Origin, FVector& Direction) const
{
    const auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
    const auto* Aim = Pawn->GetControllerAim();
    if (Aim->IsTracked())
    {
        Origin = Aim->GetComponentLocation();
        Direction = Aim->GetForwardVector();
        return true;
    }
#if PLATFORM_WINDOWS
    const auto* Player = Cast<APlayerController>(Pawn->GetController());
    if (Player && Player->bShowMouseCursor && !UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
    {
        return Player->DeprojectMousePositionToWorld(Origin, Direction);
    }
#endif
    return false;
}

void UCarSpatialConfigurator::ConfirmController()
{
    if (UsesAudiCockpitTouch() || WindowDrag || MRVehicleGrab)
    {
        return;
    }
    FVector Origin, Direction;
    if (GetPointerRay(Origin, Direction))
    {
        const FHitResult Hit = TracePanel(Origin, Direction);
        if (UWidgetComponent* Handle = GetMoveHandle(Hit); Handle && CanMoveWindows())
        {
            BeginWindowDrag(Handle, Origin + Direction * Hit.Distance, INDEX_NONE, Hit.Distance);
            return;
        }
        if (!Hit.bBlockingHit && !IsExplodedViewOpen() && BeginMRVehicleGrab(Origin, Direction, INDEX_NONE, Origin))
        {
            return;
        }
        ConfirmPointer(ControllerPointer, Origin, Direction);
    }
    else
    {
        Confirm();
    }
}

void UCarSpatialConfigurator::ReleaseControllerDrag()
{
    if (WindowDrag && WindowDrag->Hand == INDEX_NONE)
    {
        FinishWindowDrag(true);
    }
    if (MRVehicleGrab && MRVehicleGrab->Hand == INDEX_NONE)
    {
        EndMRVehicleGrab();
    }
}

FHitResult UCarSpatialConfigurator::TraceMoveHandle(const FVector& Origin, const FVector& Direction) const
{
    FHitResult Hit;
    if (CanMoveWindows())
    {
        GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * 1000, ECC_GameTraceChannel2);
    }
    return Hit;
}

FHitResult UCarSpatialConfigurator::TracePanel(const FVector& Origin, const FVector& Direction) const
{
    const FVector End = Origin + Direction * 1000;
    FHitResult Body;
    GetWorld()->LineTraceSingleByChannel(Body, Origin, End, ECC_GameTraceChannel1);
    const FHitResult MoveHit = TraceMoveHandle(Origin, Direction);
    const UWidgetComponent* Handle = GetMoveHandle(MoveHit);
    if (!Handle || (Body.GetComponent() == WristMenu && Handle->GetAttachParent() != WristMenu))
    {
        return Body;
    }
    // A grip can overlap another window at a similar depth. Leave nearer surfaces clickable.
    const double DepthTolerance = GetWorld()->GetWorldSettings()->WorldToMeters * 0.18;
    return !Body.bBlockingHit || MoveHit.Distance <= Body.Distance + DepthTolerance ? MoveHit : Body;
}

void UCarSpatialConfigurator::UpdateControllerPointer()
{
    if (UsesAudiCockpitTouch())
    {
        ControllerRay->SetVisibility(false);
        ControllerPointer->SetCustomHitResult(FHitResult());
        return;
    }
    const auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
    auto* Aim = Pawn->GetControllerAim();
    const bool bTracked = Aim->IsTracked();
    ControllerRay->SetVisibility(bTracked && WristOwner == INDEX_NONE &&
        !Pawn->IsTrackedHandVisible(false) && !Pawn->IsTrackedHandVisible(true));
    if (WindowDrag && WindowDrag->Hand == INDEX_NONE)
    {
        FVector Origin, Direction;
        if (CanMoveWindows() && WindowDrag->Handle->IsVisible() && GetPointerRay(Origin, Direction))
        {
            MoveGrabbedWindow(Origin + Direction * WindowDrag->RayDistance);
        }
        else
        {
            FinishWindowDrag(false);
        }
    }
    if (MRVehicleGrab && MRVehicleGrab->Hand == INDEX_NONE)
    {
        if (bTracked)
        {
            MoveMRVehicleGrab(Aim->GetComponentLocation() + Aim->GetForwardVector() * MRVehicleGrab->RayDistance);
        }
        else
        {
            EndMRVehicleGrab();
        }
    }
    if (!bTracked)
    {
        ControllerPointer->SetCustomHitResult(FHitResult());
        return;
    }

    const FVector Origin = Aim->GetComponentLocation();
    const FVector Direction = Aim->GetForwardVector();
    const FHitResult Hit = TracePanel(Origin, Direction);
    ControllerPointer->SetCustomHitResult(Hit);
    const double Length = MRVehicleGrab && MRVehicleGrab->Hand == INDEX_NONE ? MRVehicleGrab->RayDistance
        : Hit.bBlockingHit ? Hit.Distance : 135.0;
    if (ControllerRay->GetAttachParent() != Aim)
    {
        ControllerRay->AttachToComponent(Aim, FAttachmentTransformRules::KeepRelativeTransform);
    }
    // Keep the pointer readable even when the simulator places the controller near the eye.
    const double Start = FMath::Min(Length * 0.5, 12.0);
    ControllerRay->SetRelativeLocationAndRotation(FVector((Start + Length) * 0.5, 0, 0),
        FRotationMatrix::MakeFromZ(FVector::ForwardVector).Rotator());
    ControllerRay->SetRelativeScale3D(FVector(0.0022, 0.0022, (Length - Start) / 100.0));
}

void UCarSpatialConfigurator::ConfirmPointer(UWidgetInteractionComponent* Interaction, const FVector& Origin,
    const FVector& Direction, bool bDrivingWeatherOnly, bool bUseStableFocus)
{
    if (!Interaction || MRVehicleGrab)
    {
        return;
    }
    FHitResult Hit = TracePanel(Origin, Direction);
    if (GetMoveHandle(Hit))
    {
        return;
    }
    if (bUseStableFocus && Hit.bBlockingHit && Hit.GetComponent() && StableGazeWidget.IsValid() &&
        StableGazeHit.GetComponent() == Hit.GetComponent() &&
        FPlatformTime::Seconds() - StableGazeTime <= 0.10)
    {
        const FVector Point = Hit.GetComponent()->GetComponentTransform().TransformPosition(StableGazeLocalPoint);
        if (FVector::DotProduct((Point - Origin).GetSafeNormal(), Direction) >= FMath::Cos(FMath::DegreesToRadians(1.2)))
        {
            FHitResult FocusHit = StableGazeHit;
            FocusHit.ImpactPoint = FocusHit.Location = Point;
            Interaction->SetCustomHitResult(FocusHit);
            Interaction->TickComponent(0, LEVELTICK_All, &Interaction->PrimaryComponentTick);
            if (InteractiveWidgetUnder(*Interaction) == StableGazeWidget.Pin())
            {
                Hit = FocusHit;
            }
        }
    }
    if (bDrivingWeatherOnly && !Cast<UWidgetComponent>(Hit.GetComponent()))
    {
        return;
    }
    Interaction->SetCustomHitResult(Hit);
    Interaction->TickComponent(0, LEVELTICK_All, &Interaction->PrimaryComponentTick);
    if (Hit.bBlockingHit)
    {
        if (Interaction->IsOverHitTestVisibleWidget())
        {
            if (bDrivingWeatherOnly && Hit.GetComponent() != HandMenuEntry &&
                Hit.GetComponent() != AudiGearSelector && Hit.GetComponent() != DriveEventCard &&
                !(bWeatherPanelVisible && Hit.GetComponent() == Panels[4]))
            {
                const auto Target = InteractiveWidgetUnder(*Interaction);
                const auto Hint = Target ? Target->GetMetaData<FCockpitHintMetadata>() : nullptr;
                if (Hit.GetComponent() != Panels[3] || !Hint || !Hint->bDrivingWeather)
                {
                    return;
                }
            }
            ClickSpatialWidget(*Interaction, Hit);
        }
        return;
    }
    if (IsExplodedViewOpen())
    {
        if (ExplodedView->SelectAt(Origin, Direction))
        {
            if (IsGuideOpen()) { Guide->NarrateModule(ExplodedView->GetNarrationClip()); }
            bRefreshPanels = true;
        }
        return;
    }
    if (bMixedReality && bPlacingVehicle && Vehicle)
    {
        if (Direction.Z < -0.08)
        {
            const double FloorZ = RoomTrackingOrigin.GetLocation().Z;
            const double Distance = (FloorZ - Origin.Z) / Direction.Z;
            if (Distance > 100.0 && Distance < 950.0)
            {
                PlaceVehicleAt(Origin + Distance * Direction);
            }
        }
        return;
    }
    if (Vehicle && !IsAudiXRCockpit())
    {
        int32 BestIndex = INDEX_NONE;
        double BestDistance = 400;
        const FTransform Car = Vehicle->GetActorTransform();
        const FVector LocalOrigin = Car.InverseTransformPosition(Origin);
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(VehicleActions); ++Index)
        {
            const FVector Marker = VehicleActions[Index].Hotspot;
            if (Marker.IsZero() || ((Index == 2 || Index == 3) && !OutsideSeat.IsSet()) ||
                (Index == 0 && LocalOrigin.Y < 0) || (Index == 1 && LocalOrigin.Y > 0))
            {
                continue;
            }
            const FVector Offset = Car.TransformPosition(ShowroomTransform.InverseTransformPosition(Marker)) - Origin;
            const double Along = FVector::DotProduct(Offset, Direction);
            if (Along > 10 && Along < BestDistance && (Offset - Along * Direction).SizeSquared() < FMath::Square(17.0))
            {
                BestIndex = Index;
                BestDistance = Along;
            }
        }
        RunVehicleAction(BestIndex);
    }
}

void UCarSpatialConfigurator::ClickSpatialWidget(UWidgetInteractionComponent& Interaction, const FHitResult& Hit)
{
    const TWeakPtr<SWidget> Target = InteractiveWidgetUnder(Interaction);
    const bool bHasTarget = Target.IsValid();
    Interaction.PressPointerKey(EKeys::LeftMouseButton);
    Interaction.ReleasePointerKey(EKeys::LeftMouseButton);
    if (bHasTarget)
    {
        UWidgetComponent* HitPanel = Cast<UWidgetComponent>(Hit.GetComponent());
        DrawInteractionFeedback(HitPanel);
        TriggerPanelPinchPulse(HitPanel, Interaction.Get2DHitLocation());
        const double Now = FPlatformTime::Seconds();
        AnnouncedGazeWidget = Target;
        AnnouncedGazePanel = HitPanel;
        AnnouncedGazePixel = Interaction.Get2DHitLocation();
        GazeTargetLastSeen = Now;
        NextGazeFeedback = Now + GazeSoundCooldown;
        PlaySpatialFeedback(true, Hit);
    }
}

void UCarSpatialConfigurator::TriggerPanelPinchPulse(UWidgetComponent* Panel, const FVector2D& Pixel)
{
    if (!IsValid(Panel))
    {
        return;
    }
    const FVector2D DrawSize = Panel->GetDrawSize();
    if (DrawSize.X > 1.0 && DrawSize.Y > 1.0)
    {
        FPanelMotion& Motion = PanelMotion.FindOrAdd(Panel);
        Motion.HoverUV = FVector2D(FMath::Clamp(Pixel.X / DrawSize.X, 0.0, 1.0),
            FMath::Clamp(Pixel.Y / DrawSize.Y, 0.0, 1.0));
        Motion.HoverStrength = 1.0f;
        Motion.PinchPulse = 1.0f;
    }
}

void UCarSpatialConfigurator::KeepImmersiveBarAboveFloor(UWidgetComponent* Bar)
{
    if (bMixedReality || OutsideSeat.IsSet() || !Bar || !Bar->IsVisible()) { return; }
    const FVector Center = Bar->GetComponentLocation();
    const FVector2D Size = Bar->GetDrawSize();
    const FVector Scale = Bar->GetComponentScale();
    const FVector Across = Bar->GetRightVector() * (Size.X * 0.5 * Scale.Y);
    const FCarDriveRoute* Route = GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute();
    const double Floor = Route
        ? FMath::Max(Route->Project(Center - Across).Height, Route->Project(Center + Across).Height)
        : ShowroomTransform.GetLocation().Z - FCarDriveRoute::BodyHeightCm;
    // Allow for the full panel and its 48-unit handle with a 5-unit gap, even when it turns to face the viewer.
    const double Lowest = Center.Z - FMath::Abs(Across.Z) - (Size.Y * 0.5 + 53.0 * MenuRasterScale) * Scale.Z;
    const double Lift = Floor + 0.18 * GetWorld()->GetWorldSettings()->WorldToMeters - Lowest;
    if (Lift > 0.01)
    {
        const FVector Position = Center + FVector::UpVector * Lift;
        const FVector Eye = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation();
        Bar->SetWorldLocationAndRotation(Position, (Eye - Position).Rotation());
    }
}

void UCarSpatialConfigurator::UpdatePanelMotion(float DeltaTime)
{
    const float Dt = FMath::Clamp(DeltaTime, 0.001f, 0.05f);
    const UWidgetComponent* GrabbedWindow = WindowDrag ? Cast<UWidgetComponent>(WindowDrag->Handle->GetAttachParent()) : nullptr;

    UWidgetComponent* ActiveHoverPanel = nullptr;
    FVector2D ActiveHoverPixel = FVector2D::ZeroVector;
    if (Pointer && Pointer->GetHoveredWidgetComponent() && Pointer->GetHoveredWidgetComponent()->IsVisible())
    {
        ActiveHoverPanel = Pointer->GetHoveredWidgetComponent();
        ActiveHoverPixel = Pointer->Get2DHitLocation();
    }
    else if (ControllerPointer && ControllerPointer->GetHoveredWidgetComponent() && ControllerPointer->GetHoveredWidgetComponent()->IsVisible())
    {
        ActiveHoverPanel = ControllerPointer->GetHoveredWidgetComponent();
        ActiveHoverPixel = ControllerPointer->Get2DHitLocation();
    }

    auto StepPanel = [&](UWidgetComponent* Panel)
    {
        if (!IsValid(Panel) || !Panel->IsVisible())
        {
            return;
        }
        FPanelMotion& Motion = PanelMotion.FindOrAdd(Panel);
        // Critically damped spring entrance (Apple visionOS feel: smooth pop + fade without sluggish overshoot)
        if (!FMath::IsNearlyEqual(Motion.OpenAlpha, 1.0f, 0.003f) || FMath::Abs(Motion.OpenVelocity) > 0.005f)
        {
            constexpr float Stiffness = 240.0f;
            constexpr float Damping = 26.0f;
            const float Force = (1.0f - Motion.OpenAlpha) * Stiffness - Motion.OpenVelocity * Damping;
            Motion.OpenVelocity += Force * Dt;
            Motion.OpenAlpha = FMath::Clamp(Motion.OpenAlpha + Motion.OpenVelocity * Dt, 0.0f, 1.04f);
            if (FMath::Abs(1.0f - Motion.OpenAlpha) < 0.004f && FMath::Abs(Motion.OpenVelocity) < 0.02f)
            {
                Motion.OpenAlpha = 1.0f;
                Motion.OpenVelocity = 0.0f;
            }
            const float ClampedAlpha = FMath::Clamp(Motion.OpenAlpha, 0.0f, 1.0f);
            Motion.LastAppliedAlpha = ClampedAlpha;
            Panel->SetTintColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, ClampedAlpha));
            if (Panel != GrabbedWindow && Motion.TargetScale > 0.0)
            {
                const double PopScale = FMath::Lerp(0.945, 1.0, static_cast<double>(Motion.OpenAlpha));
                Panel->SetWorldScale3D(FVector(Motion.TargetScale * PopScale));
            }
        }
        else if (!FMath::IsNearlyEqual(Motion.LastAppliedAlpha, 1.0f, 0.005f))
        {
            Motion.LastAppliedAlpha = 1.0f;
            Panel->SetTintColorAndOpacity(FLinearColor::White);
        }

        const bool bHovered = (Panel == ActiveHoverPanel);
        if (bHovered)
        {
            const FVector2D DrawSize = Panel->GetDrawSize();
            if (DrawSize.X > 1.0 && DrawSize.Y > 1.0)
            {
                const FVector2D TargetUV(FMath::Clamp(ActiveHoverPixel.X / DrawSize.X, 0.0, 1.0),
                    FMath::Clamp(ActiveHoverPixel.Y / DrawSize.Y, 0.0, 1.0));
                if (Motion.HoverStrength < 0.02f)
                {
                    Motion.HoverUV = TargetUV;
                }
                else
                {
                    Motion.HoverUV = FMath::Vector2DInterpTo(Motion.HoverUV, TargetUV, Dt, 20.0f);
                }
            }
        }
        const float PrevHover = Motion.HoverStrength;
        Motion.HoverStrength = FMath::FInterpTo(Motion.HoverStrength, bHovered ? 1.0f : 0.0f, Dt, bHovered ? 16.0f : 9.0f);
        Motion.PinchPulse *= FMath::Exp(-Dt * 7.8f);
        if (Motion.PinchPulse < 0.003f)
        {
            Motion.PinchPulse = 0.0f;
        }
        if (bHovered || (PrevHover > 0.01f && Motion.HoverStrength <= 0.01f) || Motion.PinchPulse > 0.005f)
        {
            DrawInteractionFeedback(Panel);
        }
        if (UMaterialInstanceDynamic* MID = Panel->GetMaterialInstance())
        {
            MID->SetVectorParameterValue(TEXT("HoverUV"),
                FLinearColor(static_cast<float>(Motion.HoverUV.X), static_cast<float>(Motion.HoverUV.Y),
                    Motion.HoverStrength, Motion.PinchPulse));
        }
    };

    for (UWidgetComponent* Panel : Panels)
    {
        StepPanel(Panel);
    }
    StepPanel(HandMenuEntry);
    StepPanel(WristMenu);
    StepPanel(Yu7DriveDisplay);
    StepPanel(AudiGearSelector);
    StepPanel(DriveEventCard);
    for (UWidgetComponent* Handle : MoveHandles)
    {
        if (!IsValid(Handle))
        {
            continue;
        }
        const bool bHandleHovered = Handle->IsVisible() && (Handle == ActiveHoverPanel);
        if (auto Bar = StaticCastSharedPtr<SWindowMoveDot>(Handle->GetSlateWidget()))
        {
            Bar->SetExternalHover(bHandleHovered);
        }
        if (bHandleHovered)
        {
            DrawInteractionFeedback(Handle);
        }
    }
}

void UCarSpatialConfigurator::DrawInteractionFeedback(UWidgetComponent* Panel)
{
    if (!IsValid(Panel) || (!Panels.Contains(Panel) && !MoveHandles.Contains(Panel) && Panel != HandMenuEntry &&
        Panel != WristMenu && Panel != AudiGearSelector && Panel != DriveEventCard && Panel != Yu7DriveDisplay))
    {
        return;
    }
    auto& Redraw = QuickRedraws.FindOrAdd(Panel, {Panel->GetRedrawTime(), 0.0});
    Redraw.Value = FPlatformTime::Seconds() + 0.48;
    Panel->SetRedrawTime(0.0f);
    Panel->RequestRedraw();
}

void UCarSpatialConfigurator::UpdateGazeFeedback(bool bUsingEyeAim, double Now)
{
    UWidgetComponent* Panel = Pointer->GetHoveredWidgetComponent();
    const bool bCanHover = bUsingEyeAim && !UsesAudiCockpitTouch() && !WindowDrag && !MRVehicleGrab &&
        Panel && Panel->IsVisible() && !Panel->bHiddenInGame && !GetMoveHandle(Pointer->GetLastHitResult());
    const TSharedPtr<SWidget> Target = bCanHover ? InteractiveWidgetUnder(*Pointer) : nullptr;
    if (!Target)
    {
        DrawInteractionFeedback(PendingGazePanel.Get());
        PendingGazePanel.Reset();
        PendingGazeWidget.Reset();
        if (Now - GazeTargetLastSeen >= GazeSoundRearmDelay)
        {
            AnnouncedGazeWidget.Reset();
            AnnouncedGazePanel.Reset();
        }
        return;
    }
    GazeTargetLastSeen = Now;
    if (PendingGazeWidget.Pin() != Target)
    {
        if (PendingGazePanel.Get() != Panel)
        {
            DrawInteractionFeedback(PendingGazePanel.Get());
        }
        DrawInteractionFeedback(Panel);
        PendingGazePanel = Panel;
        PendingGazeWidget = Target;
        GazeWidgetSince = Now;
        return;
    }
    if (Now - GazeWidgetSince >= 0.055)
    {
        StableGazeWidget = Target;
        StableGazeHit = Pointer->GetLastHitResult();
        StableGazeLocalPoint = Panel->GetComponentTransform().InverseTransformPosition(StableGazeHit.ImpactPoint);
        StableGazeTime = Now;
    }
    // Some actions rebuild the Slate tree. A replacement under the same gaze point is still the same hover.
    const FVector2D Pixel = Pointer->Get2DHitLocation();
    const bool bSameSpot = AnnouncedGazePanel.Get() == Panel &&
        FVector2D::DistSquared(AnnouncedGazePixel, Pixel) < FMath::Square(10.0 * MenuRasterScale);
    if (AnnouncedGazeWidget.Pin() != Target && !bSameSpot && Now >= NextGazeFeedback &&
        Now - GazeWidgetSince >= GazeSoundDwell)
    {
        AnnouncedGazeWidget = Target;
        AnnouncedGazePanel = Panel;
        AnnouncedGazePixel = Pixel;
        NextGazeFeedback = Now + GazeSoundCooldown;
        PlaySpatialFeedback(false, Pointer->GetLastHitResult());
    }
}

void UCarSpatialConfigurator::PlaySpatialFeedback(bool bConfirm, const FHitResult& Hit)
{
    if (bMuted || !SpatialFeedbackAttenuation)
    {
        return;
    }
    USoundBase* Sound = bConfirm ? SpatialConfirmAudio.Get() : SpatialHoverAudio.Get();
    bool bSystemCue = false;
#if PLATFORM_ANDROID
    const FSystemUICue& Cue = bConfirm ? SystemConfirmCue : SystemHoverCue;
    if (!Cue.Samples.IsEmpty())
    {
        USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(this);
        Wave->NumChannels = 1;
        Wave->SetSampleRate(Cue.SampleRate);
        Wave->Duration = static_cast<float>(Cue.Samples.Num()) / Cue.SampleRate;
        Wave->QueueAudio(reinterpret_cast<const uint8*>(Cue.Samples.GetData()), Cue.Samples.Num() * sizeof(int16));
        Sound = Wave;
        bSystemCue = true;
    }
#endif
    if (!Sound)
    {
        return;
    }
    [[maybe_unused]] UAudioComponent* Audio = UGameplayStatics::SpawnSoundAtLocation(this, Sound, Hit.ImpactPoint,
        FRotator::ZeroRotator, bConfirm ? 0.9f : 0.58f, 1.0f, 0.0f, SpatialFeedbackAttenuation);
    if (Audio && bSystemCue)
    {
        Audio->StopDelayed(Sound->GetDuration() + 0.1f);
    }
#if !UE_BUILD_SHIPPING
    if (Audio && Audio->IsPlaying())
    {
        ++(bConfirm ? SpatialConfirmPlayed : SpatialHoverPlayed);
        const UPrimitiveComponent* Panel = Hit.GetComponent();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial UI audio type=%s panel=%s playing=1 duration=%.3f localized=%d source=%s"),
            bConfirm ? TEXT("confirm") : TEXT("hover"), Panel ? *Panel->GetName() : TEXT("none"),
            Sound->GetDuration(), SpatialFeedbackAttenuation->Attenuation.bSpatialize,
            bSystemCue ? TEXT("pico_system") : TEXT("project"));
    }
#endif
}

#if !UE_BUILD_SHIPPING
void UCarSpatialConfigurator::CheckSpatialFeedback()
{
    if (UsesAudiCockpitTouch() || !HandMenuEntry || !HandMenuEntry->IsVisible())
    {
        return;
    }
    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FVector Aim = (HandMenuEntry->GetComponentLocation() - Eye).GetSafeNormal();
    const FHitResult Hit = TracePanel(Eye, Aim);
    if (Hit.GetComponent() != HandMenuEntry)
    {
        UE_LOG(LogTemp, Warning, TEXT("CarSpatial UI audio regression launcher is not hit testable"));
        return;
    }
    const auto SetHit = [this](const FHitResult& Result)
    {
        Pointer->SetCustomHitResult(Result);
        Pointer->TickComponent(0, LEVELTICK_All, &Pointer->PrimaryComponentTick);
    };
    const double Now = FPlatformTime::Seconds();
    PendingGazeWidget.Reset();
    AnnouncedGazeWidget.Reset();
    AnnouncedGazePanel.Reset();
    NextGazeFeedback = 0.0;
    const int32 HoverBefore = SpatialHoverPlayed;
    const int32 ConfirmBefore = SpatialConfirmPlayed;
    SetHit(Hit);
    UpdateGazeFeedback(true, Now);
    UpdateGazeFeedback(true, Now + 0.06);
    UpdateGazeFeedback(false, Now + 0.07);
    const bool bGlanceQuiet = SpatialHoverPlayed == HoverBefore;
    UpdateGazeFeedback(true, Now + 0.4);
    UpdateGazeFeedback(true, Now + 0.60);
    const bool bDwellSound = SpatialHoverPlayed == HoverBefore + 1;
    UpdateGazeFeedback(true, Now + 0.9);
    const bool bHoldQuiet = SpatialHoverPlayed == HoverBefore + 1;
    SetHit(FHitResult());
    UpdateGazeFeedback(false, Now + 1.2);
    SetHit(Hit);
    UpdateGazeFeedback(true, Now + 1.3);
    UpdateGazeFeedback(true, Now + 1.50);
    const bool bReentrySound = SpatialHoverPlayed == HoverBefore + 2;

    const bool bWasOpen = bWorldPanelsRequested;
    FXRHandTrackingState Right;
    Right.bValid = true;
    Right.TrackingStatus = ETrackingStatus::Tracked;
    Right.HandKeyLocations.Init(Eye - FVector::UpVector * 25.0, EHandKeypointCount);
    const double Units = GetWorld()->GetWorldSettings()->WorldToMeters;
    Right.HandKeyLocations[ThumbTip] += FVector::UpVector * (0.08 * Units);
    ProcessHandInput(Eye, Aim, FXRHandTrackingState{}, Right);
    Right.HandKeyLocations[ThumbTip] = Right.HandKeyLocations[IndexTip] + FVector::UpVector * (0.01 * Units);
    ProcessHandInput(Eye, Aim, FXRHandTrackingState{}, Right);
    const bool bPinchSound = SpatialConfirmPlayed == ConfirmBefore + 1;
    const bool bActivated = bWasOpen != bWorldPanelsRequested;
    ProcessHandInput(Eye, Aim, FXRHandTrackingState{}, Right);
    SetHit(FHitResult());
    ClickSpatialWidget(*Pointer, FHitResult());
    const bool bHoldAndMissQuiet = SpatialConfirmPlayed == ConfirmBefore + 1;
    bWorldPanelsRequested = bWasOpen;
    RecallPanels();
    bHandPinched[1] = true;
    PendingGazeWidget.Reset();
    AnnouncedGazeWidget.Reset();
    AnnouncedGazePanel.Reset();
    UE_LOG(LogTemp, Display, TEXT("CarSpatial UI audio regression glance=%d dwell=%d hover_hold=%d reentry=%d pinch=%d activated=%d held_and_miss=%d"),
        bGlanceQuiet, bDwellSound, bHoldQuiet, bReentrySound, bPinchSound, bActivated, bHoldAndMissQuiet);
}
#endif

void UCarSpatialConfigurator::SetMixedReality(bool bEnable)
{
    if (bEnable && Drive && Drive->HasRoute())
    {
        Status = LOCTEXT("MRDriveActive", "结束试驾后可切换到混合现实");
        return;
    }
    if (bEnable == bMixedReality)
    {
        return;
    }
#if PLATFORM_ANDROID
    if (bEnable)
    {
        bool bSupported = false;
        bool bColor = false;
        bool bDepth = false;
        if (!UPassthroughFunctionLibraryPICO::GetSupportedPassthroughPICO(bSupported, bColor, bDepth) || !bSupported)
        {
            Status = LOCTEXT("Unavailable", "当前设备不可用混合现实。");
            UE_LOG(LogTemp, Warning, TEXT("CarSpatial passthrough unavailable"));
            return;
        }
        if (!Passthrough)
        {
            auto* RoomLayer = NewObject<UCarRoomLayer>(GetOwner(), TEXT("RoomPassthrough"));
            auto* Shape = NewObject<UPassthroughFullScreenLayerPICO>(RoomLayer);
            Shape->LayerOrder = PassthroughLayerOrder_Underlay;
            RoomLayer->Configure(Shape);
            Passthrough = RoomLayer;
            Passthrough->RegisterComponent();
        }
    }
#else
    if (bEnable)
    {
        Status = LOCTEXT("AndroidOnly", "混合现实需要 PICO 头显。");
        return;
    }
#endif
    SetDockToolsOpen(false);
    if (IsExplodedViewOpen())
    {
        ExplodedView->EndDrag();
    }
    else
    {
        CloseGuide();
    }
    if (bEnable)
    {
        ExitSeat();
        OutsideVR = GetOwner()->GetActorTransform();
        GetOwner()->SetActorTransform(RoomTrackingOrigin, false, nullptr, ETeleportType::TeleportPhysics);
    }
    else if (OutsideVR.IsSet())
    {
        GetOwner()->SetActorTransform(OutsideVR.GetValue(), false, nullptr, ETeleportType::TeleportPhysics);
        OutsideVR.Reset();
    }
    ResetWindowPositions();
    if (Passthrough)
    {
        Passthrough->SetVisibility(bEnable);
    }
    for (ULevelStreaming* Level : GetWorld()->GetStreamingLevels())
    {
        if (Level->GetWorldAssetPackageName().EndsWith(TEXT("/Configurator_Env")))
        {
            Level->SetShouldBeVisible(!bEnable);
        }
    }
    for (TActorIterator<AActor> Actor(GetWorld()); Actor; ++Actor)
    {
        if (Actor->ActorHasTag(TEXT("VRBackdrop")))
        {
            Actor->SetActorHiddenInGame(bEnable);
        }
    }
    EndMRVehicleGrab();
    bMixedReality = bEnable;
    GetWorld()->GetSubsystem<UCarDriveMap>()->SetSceneVisible(!bEnable);
    if (Vehicle && bEnable)
    {
        RestoreMRVehiclePose();
    }
    else if (Vehicle)
    {
        Vehicle->SetActorTransform(ShowroomTransform, false, nullptr, ETeleportType::TeleportPhysics);
        GetWorld()->GetSubsystem<UCarModelComparison>()->AlignYu7(ShowroomTransform);
        if (Drive && GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute())
        {
            Drive->AlignAtMapStart();
        }
    }
    UpdateExteriorOcclusion();
    ApplyRenderProfile();
    bWeatherPanelVisible = false;
    bDriveMapPanelVisible = false;
    bExteriorOptionsVisible = false;
    if (Weather.IsValid())
    {
        Weather->SetShowroomVisible(!bEnable);
    }
    bPlacingVehicle = false;
    Status = !bEnable ? LOCTEXT("ImmersiveMode", "沉浸") : IsExplodedViewOpen()
        ? LOCTEXT("MixedExplodedStatus", "透视 · 拆解") : LOCTEXT("MixedStatus", "单手捏住拖动 · 双手缩放与旋转");
    bRefreshPanels = true;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial mode=%s"), bEnable ? TEXT("MR") : TEXT("VR"));
}

void UCarSpatialConfigurator::PlaceCar()
{
    if (!bMixedReality || !Vehicle)
    {
        return;
    }
    EndMRVehicleGrab();
    Status = LOCTEXT("PlaceHint", "看向地面，捏合或用扳机确认");
    bPlacingVehicle = true;
}

void UCarSpatialConfigurator::UpdateMenuEntry(bool bHeadRelative)
{
    if (PlacedWindows.Contains(HandMenuEntry.Get()) || (WindowDrag && WindowDrag->Handle->GetAttachParent() == HandMenuEntry))
    {
        return;
    }
    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FRotator View = Camera->GetComponentRotation();
    TOptional<FTransform> CockpitAnchor;
    if (IsAudiXRCockpit() || Panels[4]->IsVisible())
    {
        CockpitAnchor = GetAudiCockpitMenuAnchor();
    }
    const bool bCockpitEntry = CockpitAnchor.IsSet();
    const FVector AnchorEye = bCockpitEntry ? CockpitAnchor->GetLocation() : Eye;
    const FRotationMatrix Basis(bCockpitEntry ? CockpitAnchor->Rotator() : FRotator(View.Pitch, View.Yaw, 0.0));
    const FVector Forward = Basis.GetUnitAxis(EAxis::X);
    const bool bSeated = OutsideSeat.IsSet();
    const bool bViewsOpen = Panels[ViewPanelIndex]->IsVisible();
    const bool bGuidePanelOpen = bViewsOpen && IsGuideOpen();
    if (HandMenuEntry->IsVisible() && bMenuEntryCockpitAnchored == bCockpitEntry &&
        bMenuAnchorSeated == bSeated && bMenuAnchorViewsOpen == bViewsOpen && bMenuAnchorGuideOpen == bGuidePanelOpen)
    {
        const bool bSameAnchor = bCockpitEntry
            ? AnchorEye.Equals(MenuAnchorEye, 0.05) && Forward.Equals(MenuAnchorForward, 0.001)
            : !bHeadRelative && FVector::DistSquared(AnchorEye, MenuAnchorEye) < FMath::Square(bSeated ? 18.0 : 45.0) &&
                FVector::DotProduct(Forward, MenuAnchorForward) > 0.79;
        if (bSameAnchor)
        {
            return;
        }
    }
    MenuAnchorEye = AnchorEye;
    MenuAnchorForward = Forward;
    bMenuAnchorSeated = bSeated;
    bMenuAnchorViewsOpen = bViewsOpen;
    bMenuAnchorGuideOpen = bGuidePanelOpen;
    bMenuEntryCockpitAnchored = bCockpitEntry;
    const FVector Right = Basis.GetUnitAxis(EAxis::Y);
    const FVector Up = Basis.GetUnitAxis(EAxis::Z);
    const double Scale = GetWorld()->GetWorldSettings()->WorldToMeters / 100.0;
    const bool bWheelView = IsAudiWheelView();
    const double Side = bGuidePanelOpen ? 3.5 : bWheelView ? (bViewsOpen ? 27.5 : 67.0) : (bViewsOpen ? 11.0 : 27.5);
    const FVector Offset = bSeated
        ? Forward * 42.0 + Right * (bCockpitEntry ? 14.0 : 11.0) + Up * (bViewsOpen ? 15.8 : 7.0)
        : Forward * 105.0 + Right * Side + Up * (bGuidePanelOpen ? 25.0 : bWheelView ? 24.0 : 17.5);
    const FVector Desired = AnchorEye + Offset * Scale;
    const FRotator Rotation = (AnchorEye - Desired).Rotation();
    const double DesiredScale = (bSeated ? 0.039 : 0.097) * Scale / MenuRasterScale;
    const double Fit = UsesAudiExteriorLayout()
        ? FitAudiExteriorWindow(HandMenuEntry, Eye, Desired, Rotation, DesiredScale) : 1.0;
    const FVector Position = FMath::Lerp(AnchorEye, Desired, Fit);
    const double BaseScale = DesiredScale * Fit;
    HandMenuEntry->SetWorldScale3D(FVector(BaseScale));
    HandMenuEntry->SetWorldLocationAndRotation(Position, Rotation);
    SetWindowReadabilityReference(HandMenuEntry, Eye, BaseScale);
    HandMenuEntry->SetVisibility(true);
    HandMenuEntry->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
}

void UCarSpatialConfigurator::UpdateHandInput(float DeltaTime, FVector Origin, FVector Direction)
{
    FXRHandTrackingState Left;
    FXRHandTrackingState Right;
    UHeadMountedDisplayFunctionLibrary::GetHandTrackingState(GetOwner(), EXRSpaceType::UnrealWorldSpace, EControllerHand::Left, Left);
    UHeadMountedDisplayFunctionLibrary::GetHandTrackingState(GetOwner(), EXRSpaceType::UnrealWorldSpace, EControllerHand::Right, Right);
#if !UE_BUILD_SHIPPING
    if (WristTestSeconds >= 0.0f || bWristPreview)
    {
        Left = FXRHandTrackingState{};
        Right = FXRHandTrackingState{};
        if (!bWristPreview)
        {
            WristTestSeconds += DeltaTime;
        }
        ReadWristTestHands(Left, Right, Origin, Direction);
    }
    if (!BenchmarkRoute.IsEmpty())
    {
        if (bDriverSeated && IsEngineOn() && GetWorld()->GetRealTimeSeconds() < BenchmarkEndTime &&
            !(bFastRoadValidation && Drive->HasReachedRoadEnd() && Drive->IsParked()))
        {
            Drive->ReadBenchmarkHands(BenchmarkRoute, Left, Right);
            if (bBenchmarkRightHandOnly)
            {
                Left = {};
            }
        }
        else
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial benchmark drive finished trip_m=%.1f speed_kph=%.1f"),
                Drive->GetTripKm() * 1000.0f, Drive->GetSpeedExactKph());
            Drive->RequestPark();
            BenchmarkRoute.Reset();
            if (bFastRoadValidation)
            {
                GetWorld()->GetWorldSettings()->SetTimeDilation(1.0f);
                bFastRoadValidation = false;
            }
        }
    }
#endif
    UpdateWristMenu(DeltaTime, Left);
    UpdateMoveHandles();
    const FXRHandTrackingState Untracked;
    const bool bCockpitTouch = UsesAudiCockpitTouch();
    const bool bAudiGaze = IsAudiXRCockpit() && !bCockpitTouch;
    const FTransform AimCarPose = bAudiGaze ? Vehicle->GetActorTransform() : FTransform::Identity;
    if (bCockpitTouch)
    {
        // Touch and the physical controls must use the same pose, before the driving rig moves.
        const int32 PreviousView = GalleryViewIndex;
        ProcessHandInput(Origin, Direction, Left, Right, bDriverSeated && Drive && Drive->IsHoldingSelector(), DeltaTime);
        if (!UsesAudiCockpitTouch() || GalleryViewIndex != PreviousView)
        {
            return;
        }
    }
    const bool bWindowGesture = WindowDrag.IsSet() || (!bCockpitTouch && CanMoveWindows() &&
        (IsHandTracked(Left) || IsHandTracked(Right)) &&
        GetMoveHandle(TracePanel(Origin, Direction)));
    const FXRHandTrackingState& CabinLeft = bWindowGesture ? Untracked : Left;
    const FXRHandTrackingState& CabinRight = bWindowGesture ? Untracked : Right;
    const bool bDrivingSeat = bDriverSeated && Drive;
    const bool bYu7Driver = bDrivingSeat && Drive->IsElectric();
    bYu7BrakeWasPinched = false;
    const bool bEngineOn = IsEngineOn();
    const bool bWasHoldingWheel = bDrivingSeat && !bYu7Driver && Drive->HasWheelGrip();
    const bool bWasHoldingSelector = bDrivingSeat && !bYu7Driver && Drive->IsHoldingSelector();
    bool bCabinGesture = false;
    if (Cabin)
    {
        // Evaluate finger contact before moving the rig to keep tracking and switch coordinates in the same frame.
        bCabinGesture = Cabin->UpdateControls(CabinLeft, CabinRight,
            (IsAudiXRCockpit() || bDrivingSeat) && !IsYu7Comparison() && !bWasHoldingWheel && !bWasHoldingSelector,
            [this](ECarCabinControl Control, bool bLower) { ActivateCabinControl(Control, bLower); });
    }
    if (bDrivingSeat)
    {
        if (bYu7Driver)
        {
            Drive->Update(DeltaTime, false, Untracked, Untracked, false, nullptr);
        }
        else
        {
            const bool bAllowEasyInput = !Drive->IsEasyDriving() || (!bWorldPanelsRequested && !TracePanel(Origin, Direction).bBlockingHit);
            TOptional<FCarKeyboardDrive> Keyboard;
#if !PLATFORM_ANDROID
            if (Drive == AudiDrive && !UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled() &&
                !IsHandTracked(CabinLeft) && !IsHandTracked(CabinRight))
            {
                if (const auto* Player = Cast<APlayerController>(CastChecked<APawn>(GetOwner())->GetController()))
                {
                    Keyboard = FCarKeyboardDrive{float(Player->IsInputKeyDown(EKeys::D)) - float(Player->IsInputKeyDown(EKeys::A)),
                        Player->IsInputKeyDown(EKeys::W), Player->IsInputKeyDown(EKeys::S) || Player->IsInputKeyDown(EKeys::SpaceBar)};
                }
            }
#endif
            Drive->Update(DeltaTime, bEngineOn, CabinLeft, CabinRight, bAllowEasyInput, Keyboard ? &Keyboard.GetValue() : nullptr);
            if (Drive->ConsumeGearShifted())
            {
                PlayGearShiftAudio();
            }
            if (Drive->ConsumeCrashTriggered())
            {
                const bool bSevere = Drive->IsLastCrashSevere();
                PlayCrashAudio(bSevere);
                if (Cabin)
                {
                    Cabin->SetHazardLights(true);
                    if (bSevere)
                    {
                        Cabin->TriggerSevereCrashEffects();
                    }
                }
                if (auto* Maps = GetWorld()->GetSubsystem<UCarDriveMap>())
                {
                    Maps->TriggerDamagedTrafficCar(Vehicle->GetActorLocation(), bSevere);
                }
                if (bSevere)
                {
                    Status = LOCTEXT("SevereCrashTriggeredStatus", "安全气囊已弹出 · 即将显示救援选项");
                    GetWorld()->GetTimerManager().ClearTimer(CrashCardDelayTimer);
                    GetWorld()->GetTimerManager().SetTimer(CrashCardDelayTimer,
                        FTimerDelegate::CreateWeakLambda(this, [this]
                        {
                            if (Drive && Drive->IsCrashActive())
                            {
                                ShowDriveEventCard(static_cast<uint8>(EDriveEventCard::Crash));
                            }
                        }), 0.95f, false);
                }
                else
                {
                    Status = LOCTEXT("CrashTriggeredStatus", "轻微碰撞已制动 · 请选择回正继续或返回起点");
                    ShowDriveEventCard(static_cast<uint8>(EDriveEventCard::Crash));
                }
            }
            if (Drive->ConsumeRoadEndTriggered())
            {
                PlayArrivalAudio();
                Status = LOCTEXT("RoadEndArrivedStatus", "已抵达终点站，减速驻车查看试驾结算");
            }
            if (Drive->HasReachedRoadEnd() && !Drive->IsCrashActive() && !bArrivalCardDismissed &&
                ActiveDriveEventCard == EDriveEventCard::None && (Drive->IsParked() || Drive->GetSpeedExactKph() < 1.5f))
            {
                if (!Drive->IsParked())
                {
                    Drive->RequestPark();
                }
                ShowDriveEventCard(static_cast<uint8>(EDriveEventCard::Arrival));
            }
        }
#if PLATFORM_ANDROID
        // Switch once on leaving or returning to Park, rather than following momentary speed.
        const bool bReduceTrim = !Drive->IsParked();
        if (bReduceMovingCabinGeometry != bReduceTrim)
        {
            bReduceMovingCabinGeometry = bReduceTrim;
            if (!bYu7Driver)
            {
                UpdateCabinMeshDetail();
            }
            ApplyRenderProfile();
        }
#endif
        if (!bYu7Driver)
        {
            UpdateCabinLightPose();
        }
        const int32 Rpm = FMath::RoundToInt(Drive->GetEngineRPM() / 25.0f) * 25;
        if (Rpm != PreviousEngineRPM && IsValid(EngineIdleAudio))
        {
            EngineIdleAudio->SetPitchMultiplier(FMath::Clamp(1.0f + (Rpm - 830.0f) * 0.00024f, 0.85f, 1.9f));
            PreviousEngineRPM = Rpm;
        }
    }
    if (Cabin)
    {
        const auto* Map = GetWorld()->GetSubsystem<UCarDriveMap>();
        const bool bRoad = Map->GetRoute() && !bMixedReality && !IsYu7Comparison();
        bInRoadTunnel = bRoad && Map->GetVehicleTunnelState(Vehicle->GetActorLocation());
        const bool bLightsForTunnel = bRoad && Map->GetVehicleTunnelState(Vehicle->GetActorLocation(), true);
        const bool bWeatherLights = Weather.IsValid() && Weather->NeedsRoadHeadlights();
        Cabin->UpdateRoadHeadlights(bRoad, bEngineOn, bWeatherLights, bLightsForTunnel);
        Cabin->SetOncomingWarning(bRoad && bDrivingSeat && !bYu7Driver && Map->IsOncomingWarningActive() &&
            (!Drive || !Drive->IsCrashActive()));
        if (Weather.IsValid())
        {
            Weather->SetTunnelSheltered(bInRoadTunnel && OutsideSeat.IsSet());
        }
        Cabin->SetInstrumentsVisible(bDrivingSeat && !bYu7Driver, bEngineOn && !bYu7Driver);
        Cabin->Update(DeltaTime, bEngineOn && !bYu7Driver);
    }
    UpdateYu7Display();
    UpdateAudiGearSelector();
    UpdateDriveEventCard();
    if (bDrivingSeat && !Drive->IsParked())
    {
        UpdateIgnitionTouch(Untracked, Untracked);
    }
    else
    {
        UpdateIgnitionTouch(CabinLeft, CabinRight);
    }
    if (!bCockpitTouch)
    {
        if (bAudiGaze)
        {
            // The vehicle and its UI moved together during the driving update.
            const FTransform CurrentPose = Vehicle->GetActorTransform();
            Origin = CurrentPose.TransformPosition(AimCarPose.InverseTransformPosition(Origin));
            Direction = CurrentPose.TransformVectorNoScale(AimCarPose.InverseTransformVectorNoScale(Direction));
        }
        Pointer->SetCustomHitResult(TracePanel(Origin, Direction));
        ProcessHandInput(Origin, Direction, Left, Right,
            bCabinGesture || bWasHoldingSelector || (bYu7Driver && Drive->IsHoldingSelector()), DeltaTime);
    }
}

void UCarSpatialConfigurator::UpdateWristMenu(float DeltaTime, const FXRHandTrackingState& Left)
{
    if (!CVarWristMenuAutoOpen.GetValueOnGameThread())
    {
        if (WristMenu->IsVisible())
        {
            CloseWristMenu();
        }
        return;
    }
    if (MRVehicleGrab || OutsideSeat.IsSet() || PlacedWindows.Contains(WristMenu.Get()) ||
        (WindowDrag && WindowDrag->Handle->GetAttachParent() == WristMenu))
    {
        return;
    }
    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FVector Forward = Camera->GetForwardVector();
    const double Scale = GetWorld()->GetWorldSettings()->WorldToMeters;
    const TOptional<FVector> Position = RaisedWristPosition(Left, false, Eye, Forward, Scale, WristOwner != INDEX_NONE);
    if (WristOwner == INDEX_NONE)
    {
        WristRaiseSeconds = Position.IsSet() ? WristRaiseSeconds + DeltaTime : 0.0f;
        if (!Position.IsSet() || WristRaiseSeconds < WristShowDelay)
        {
            return;
        }
        WristOwner = 0;
        WristMenu->SetWorldLocationAndRotation(*Position, (Eye - *Position).Rotation());
        WristMenu->SetVisibility(true);
        WristMenu->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial wrist menu open hand=left"));
    }

    if (!Position.IsSet())
    {
        WristLowerSeconds += DeltaTime;
        const float CloseDelay = IsHandTracked(Left) ? WristHideDelay : WristTrackingGrace;
        if (WristLowerSeconds >= CloseDelay)
        {
            CloseWristMenu();
        }
        return;
    }
    WristLowerSeconds = 0.0f;
    constexpr float FollowSpeed = 12.0f;
    const FVector Smoothed = FMath::VInterpTo(WristMenu->GetComponentLocation(), *Position, DeltaTime, FollowSpeed);
    const FRotator Orientation = FMath::RInterpTo(WristMenu->GetComponentRotation(), (Eye - Smoothed).Rotation(), DeltaTime, FollowSpeed);
    WristMenu->SetWorldLocationAndRotation(Smoothed, Orientation);
}

void UCarSpatialConfigurator::CloseWristMenu()
{
    if (WindowDrag && WindowDrag->Handle->GetAttachParent() == WristMenu)
    {
        FinishWindowDrag(false);
    }
    PlacedWindows.Remove(WristMenu.Get());
    if (const auto* Reference = WindowReadability.Find(WristMenu.Get()))
    {
        WristMenu->SetWorldScale3D(FVector(Reference->BaseScale));
        WindowReadability.Remove(WristMenu.Get());
    }
    WristMenu->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    WristMenu->SetVisibility(false);
    WristOwner = INDEX_NONE;
    WristRaiseSeconds = WristLowerSeconds = 0.0f;
}

void UCarSpatialConfigurator::ShowWristPage(int32 Page, int32 Group)
{
    WristPage = Page;
    WristGroup = Group;
    WristPageOffset = 0;
    bWristRefresh = true;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial wrist page=%d group=%d"), Page, Group);
}

void UCarSpatialConfigurator::ActivateWristAction(int32 Index, const TFunction<void()>& Action)
{
    UE_LOG(LogTemp, Display, TEXT("CarSpatial wrist menu action=%d page=%d"), Index, WristPage);
#if !UE_BUILD_SHIPPING
    if (WristTestSeconds >= 0.0f)
    {
        ++WristTestClicks;
        WristTestActions |= 1 << Index;
    }
#endif
    Action();
    bWristRefresh = true;
}

void UCarSpatialConfigurator::ProcessHandInput(const FVector& Origin, const FVector& Direction,
    const FXRHandTrackingState& Left, const FXRHandTrackingState& Right, bool bCabinGesture, float DeltaTime)
{
    auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
    const double Scale = GetWorld()->GetWorldSettings()->WorldToMeters;
    const bool bCockpitTouch = UsesAudiCockpitTouch();
    const FXRHandTrackingState* Hands[] = {&Left, &Right};
    FVector Grips[2] = {FVector::ZeroVector, FVector::ZeroVector};
    uint8 Tracked = 0;
    uint8 Pinched = 0;
    uint8 Pressed = 0;
    int32 PressedHand = INDEX_NONE;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Hands); ++Index)
    {
        const FXRHandTrackingState& Hand = *Hands[Index];
        const bool bTracked = IsHandTracked(Hand);
        Pawn->SetTrackedHandVisible(Index == 1, bTracked);
        if (!bTracked)
        {
            bHandPinched[Index] = true;
            continue;
        }
        const bool bWasPinched = bHandPinched[Index];
        const auto& Joints = Hand.HandKeyLocations;
        Grips[Index] = (Joints[IndexTip] + Joints[ThumbTip]) * 0.5;
        Tracked |= 1 << Index;
        const double Distance = FVector::Dist(Joints[ThumbTip], Joints[IndexTip]);
        bHandPinched[Index] = Distance < Scale * (bWasPinched ? 0.039 : 0.024);
        if (bHandPinched[Index])
        {
            Pinched |= 1 << Index;
            if (!bWasPinched && (bCockpitTouch || !IsLookingAtPalm(Hand, Index == 1, Origin, Direction)))
            {
                Pressed |= 1 << Index;
                if (WristOwner == INDEX_NONE || Index == 1)
                {
                    PressedHand = Index;
                }
            }
        }
    }
    if (WindowDrag)
    {
        const int32 Hand = WindowDrag->Hand;
        if (Hand != INDEX_NONE)
        {
            if (!CanMoveWindows() || !WindowDrag->Handle->IsVisible())
            {
                FinishWindowDrag(false);
            }
            else if (!IsHandTracked(*Hands[Hand]))
            {
                WindowDrag->TrackingGap += DeltaTime;
                if (WindowDrag->TrackingGap > 0.14f)
                {
                    FinishWindowDrag(true);
                }
            }
            else if (!bHandPinched[Hand])
            {
                FinishWindowDrag(true);
            }
            else
            {
                WindowDrag->TrackingGap = 0.0f;
                MoveGrabbedWindow(Grips[Hand], DeltaTime);
            }
        }
        return;
    }
    if (IsExplodedViewOpen() && ExplodedView->IsDragging())
    {
        const int32 Hand = ExplodedView->GetDragHand();
        if ((Tracked & Pinched & (1u << Hand)) != 0)
        {
            ExplodedView->UpdateDrag(Grips[Hand]);
        }
        else
        {
            ExplodedView->EndDrag();
        }
        return;
    }
    if (MRVehicleGrab)
    {
        UpdateMRVehicleHandGrab(Grips, Tracked, Pinched, Pressed, DeltaTime);
        return;
    }
    if (bCockpitTouch)
    {
        if (bCabinGesture)
        {
            ResetCockpitTouch();
            return;
        }
        if (PressedHand != INDEX_NONE && CanMoveWindows())
        {
            const FVector Grip = Grips[PressedHand];
            for (UWidgetComponent* Handle : MoveHandles)
            {
                if (!Handle->IsVisible() || Handle->bHiddenInGame)
                {
                    continue;
                }
                const FVector Offset = Grip - Handle->GetComponentLocation();
                const FVector Normal = Handle->GetForwardVector();
                const double Depth = FVector::DotProduct(Offset, Normal);
                const double Radius = FMath::Max(0.013 * Scale, 20.0 * Handle->GetComponentScale().Y);
                if (Depth >= -0.005 * Scale && Depth <= 0.028 * Scale &&
                    (Offset - Depth * Normal).SizeSquared() <= FMath::Square(Radius))
                {
                    ResetCockpitTouch();
                    BeginWindowDrag(Handle, Grip, PressedHand);
                    return;
                }
            }
        }
        UpdateCockpitTouch(Left, Right);
        return;
    }
    if (PressedHand == INDEX_NONE || bCabinGesture)
    {
        return;
    }
    if (bDriverSeated && Drive && Drive->HasWheelGrip())
    {
        // Keep the hand used for steering and acceleration out of the UI input path.
        if ((Pressed & 1u) != 0 && IsAudiXRCockpit() && Drive->IsAudiSteeringWithRightHandOnly())
        {
            ConfirmPointer(Pointer, Origin, Direction, true, true);
        }
        return;
    }
    // Hand pinches select visible UI. Physical car buttons have their own contact path.
    const FHitResult Hit = TracePanel(Origin, Direction);
    if (UWidgetComponent* Handle = GetMoveHandle(Hit); Handle && CanMoveWindows())
    {
        BeginWindowDrag(Handle, Grips[PressedHand], PressedHand);
        return;
    }
    if (Cast<UWidgetComponent>(Hit.GetComponent()))
    {
        ConfirmPointer(Pointer, Origin, Direction, false, true);
        return;
    }
    if (IsExplodedViewOpen())
    {
        if (ExplodedView->BeginDrag(Origin, Direction, Grips[PressedHand], PressedHand))
        {
            if (IsGuideOpen()) { Guide->NarrateModule(ExplodedView->GetNarrationClip()); }
            bRefreshPanels = true;
        }
        return;
    }
    if (bMixedReality)
    {
        if (bPlacingVehicle)
        {
            ConfirmPointer(Pointer, Origin, Direction);
        }
        else if (BeginMRVehicleGrab(Origin, Direction, PressedHand, Grips[PressedHand]))
        {
            UpdateMRVehicleHandGrab(Grips, Tracked, Pinched, Pressed, DeltaTime);
        }
        return;
    }
#if !PLATFORM_ANDROID
    ConfirmPointer(Pointer, Origin, Direction);
#endif
}

void UCarSpatialConfigurator::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    if (!Pointer)
    {
        return;
    }
#if PLATFORM_ANDROID
    if (OutsideSeat.IsSet())
    {
        UpdateCabinLighting();
    }
#endif
    if (bRefreshPanels)
    {
        bRefreshPanels = false;
        RefreshPanels();
    }
    if (bGuideResizeRequested)
    {
        bGuideResizeRequested = false;
        if (IsGuideOpen() && IsExplodedViewOpen())
        {
            UWidgetComponent* Panel = Panels[ViewPanelIndex];
            if (const auto Widget = Panel->GetSlateWidget())
            {
                Widget->Invalidate(EInvalidateWidgetReason::Layout);
                Widget->SlatePrepass(1.0f);
                const int32 Height = FMath::CeilToInt(Widget->GetDesiredSize().Y + 8 * MenuRasterScale);
                Panel->SetDrawSize(FVector2D(610 * MenuRasterScale, Height));
                DrawInteractionFeedback(Panel);
                bPanelsReady = false;
            }
        }
    }
    if (!bPanelsReady)
    {
        RecallPanels();
    }
    if (bWristRefresh)
    {
        bWristRefresh = false;
        SetMenuWidget(WristMenu, BuildWristMenu());
    }
    FVector Origin = GetOwner()->GetActorLocation();
    FVector Direction = GetOwner()->GetActorForwardVector();
    [[maybe_unused]] const bool bUsingEyeAim = GetAim(Origin, Direction);
#if !UE_BUILD_SHIPPING
    if (bUsingEyeAim && !bLoggedEyeAim)
    {
        bLoggedEyeAim = true;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial eye gaze valid"));
    }
#endif
    UpdateMenuEntry(bUsingEyeAim);
    UpdateWindowReadability(CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation());
    UpdateHandInput(DeltaTime, Origin, Direction);
    const bool bDrivingLayout = IsAudiDriving();
    if (bAudiDrivingLayout != bDrivingLayout)
    {
        bAudiDrivingLayout = bDrivingLayout;
        PlacedWindows.Remove(Panels[3].Get());
        PlacedWindows.Remove(Panels[4].Get());
        bRefreshPanels = true;
        bPanelsReady = false;
    }
    UpdateExplodedView(DeltaTime);
    const double Now = FPlatformTime::Seconds();
    for (auto It = QuickRedraws.CreateIterator(); It; ++It)
    {
        UWidgetComponent* Panel = It.Key().Get();
        if (!Panel)
        {
            It.RemoveCurrent();
            continue;
        }
        if (Now >= It.Value().Value)
        {
            Panel->SetRedrawTime(It.Value().Key);
            if (Panel->GetManuallyRedraw())
            {
                Panel->RequestRedraw();
            }
            It.RemoveCurrent();
        }
        else if (Panel->GetManuallyRedraw())
        {
            // Keep manual-redraw widgets (like MoveHandles) animating smoothly at full headset FPS until spring settles.
            Panel->RequestRedraw();
        }
    }
    if (Now >= NextCockpitHintUpdate)
    {
        NextCockpitHintUpdate = Now + 0.05;
        UpdateCockpitHint(Origin, Direction, Now);
    }
    UpdateGazeFeedback(bUsingEyeAim, Now);
    UpdateControllerPointer();
    UpdatePanelMotion(DeltaTime);
    if (Panels.IsValidIndex(3)) { KeepImmersiveBarAboveFloor(Panels[3]); }
    KeepImmersiveBarAboveFloor(HandMenuEntry);
}

#if !UE_BUILD_SHIPPING
UWidgetComponent* UCarSpatialConfigurator::GetCockpitTestPanel(FName Target) const
{
    if (Target == TEXT("launcher")) { return HandMenuEntry; }
    if (Target == TEXT("dock")) { return Panels[3]; }
    if (Target == TEXT("details")) { return Panels[4]; }
    if (Target == TEXT("views")) { return Panels[ViewPanelIndex]; }
    if (Target == TEXT("screen")) { return GetWorld()->GetSubsystem<UCarInfotainment>()->GetPoweredScreen(); }
    return nullptr;
}

void UCarSpatialConfigurator::CheckCockpitGaze(FName Target, FVector2D Pixel, bool bLeft)
{
    UWidgetComponent* Panel = GetCockpitTestPanel(Target);
    if (!Panel || !Panel->IsVisible())
    {
        return;
    }
    if (Target != TEXT("screen"))
    {
        Pixel *= MenuRasterScale;
    }
    const FVector2D Local = Panel->GetCurrentDrawSize() * Panel->GetPivot() - Pixel;
    const FVector Point = Panel->GetComponentTransform().TransformPosition(FVector(0, Local.X, Local.Y));
    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FVector Aim = (Point - Eye).GetSafeNormal();
    FVector RealOrigin, RealDirection;
    const bool bEyeTracking = GetAim(RealOrigin, RealDirection);
    const FHitResult Hit = TracePanel(Eye, Aim);
    if (Hit.GetComponent() != Panel)
    {
        UE_LOG(LogTemp, Warning, TEXT("CarSpatial cockpit gaze target=%s blocked_by=%s"), *Target.ToString(),
            *GetNameSafe(Hit.GetComponent()));
        return;
    }
    const double Units = GetWorld()->GetWorldSettings()->WorldToMeters;
    const FXRHandTrackingState Untracked;
    FXRHandTrackingState Hand;
    Hand.bValid = true;
    Hand.TrackingStatus = ETrackingStatus::Tracked;
    const auto Sample = [&](const FVector& Tip, bool bPinched)
    {
        Hand.HandKeyLocations.Init(Tip, EHandKeypointCount);
        Hand.HandKeyLocations[ThumbTip] += FVector::UpVector * (bPinched ? .01 : .08) * Units;
        ProcessHandInput(Eye, Aim, bLeft ? Hand : Untracked, bLeft ? Untracked : Hand);
    };
    const int32 Before = SpatialConfirmPlayed;
    const FVector Normal = Panel->GetForwardVector();
    Sample(Point + Normal * (.05 * Units), false);
    Sample(Point, false);
    const bool bContactQuiet = SpatialConfirmPlayed == Before;
    const FVector Remote = Eye + Camera->GetRightVector() * (.18 * Units) - FVector::UpVector * (.45 * Units);
    Sample(Remote, false);
    Sample(Remote, true);
    const bool bConfirmed = SpatialConfirmPlayed == Before + 1;
    Sample(Remote, true);
    const bool bOnce = SpatialConfirmPlayed == Before + 1;
    ProcessHandInput(Eye, Aim, Untracked, Untracked);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit gaze target=%s eye=%d direct_touch=%d contact_quiet=%d confirm=%d once=%d hand=%s"),
        *Target.ToString(), bEyeTracking, UsesAudiCockpitTouch(), bContactQuiet, bConfirmed, bOnce,
        bLeft ? TEXT("left") : TEXT("right"));
}

void UCarSpatialConfigurator::CheckCockpitTouch(FName Target, FVector2D Pixel, bool bLeft)
{
    UWidgetComponent* Panel = GetCockpitTestPanel(Target);
    if (!Panel || !Panel->IsVisible())
    {
        UE_LOG(LogTemp, Warning, TEXT("CarSpatial cockpit touch check target=%s unavailable"), *Target.ToString());
        return;
    }

    UpdateMoveHandles();
    ResetCockpitTouch();
    if (Target != TEXT("screen"))
    {
        Pixel *= MenuRasterScale;
    }
    const FVector2D Local = Panel->GetCurrentDrawSize() * Panel->GetPivot() - Pixel;
    const FVector Point = Panel->GetComponentTransform().TransformPosition(FVector(0, Local.X, Local.Y));
    const FVector Normal = Panel->GetForwardVector();
    const FVector Along = Panel->GetRightVector();
    const double Units = GetWorld()->GetWorldSettings()->WorldToMeters;
    const FXRHandTrackingState Untracked;
    FXRHandTrackingState Hand;
    Hand.bValid = true;
    Hand.TrackingStatus = ETrackingStatus::Tracked;
    const auto Sample = [&](double Depth, bool bPinched, bool bTracked = true, bool bAimAtPanel = true)
    {
        const FVector Tip = Point + Normal * Depth * Units;
        Hand.HandKeyLocations.Init(Tip, EHandKeypointCount);
        Hand.HandKeyLocations[ThumbTip] += Along * (bPinched ? .012 : .066) * Units;
        const auto& Tracked = bTracked ? Hand : Untracked;
        ProcessHandInput(Point + Normal * 0.2 * Units, bAimAtPanel ? -Normal : Along,
            bLeft ? Tracked : Untracked, bLeft ? Untracked : Tracked);
    };
    const int32 Before = CockpitTouchClicks;
    Sample(.18, false);
    Sample(.18, true);
    const bool bNoAimPinch = CockpitTouchClicks == Before;
    Confirm();
    ConfirmController();
    const bool bNoRemoteConfirm = CockpitTouchClicks == Before;
    Sample(.06, false);
    Sample(.011, false);
    const bool bNoHover = CockpitTouchClicks == Before;
    Sample(0.0, false, false);
    Sample(0.0, false);
    const bool bNoTrackingReentryClick = CockpitTouchClicks == Before;
    Sample(.03, false, true, false);
    Sample(0.0, false, true, false);
    const bool bTapped = CockpitTouchClicks == Before + 1;
    if (UsesAudiCockpitTouch())
    {
        Sample(0.0, false, true, false);
        Sample(-.006, false, true, false);
        Sample(.03, false, true, false);
    }
    const bool bOnce = CockpitTouchClicks == Before + 1;
    ResetCockpitTouch();
    UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit touch check target=%s hand=%s pinch_ignored=%d remote_ignored=%d hover_ignored=%d reentry_ignored=%d tapped=%d once=%d"),
        *Target.ToString(), bLeft ? TEXT("left") : TEXT("right"), bNoAimPinch, bNoRemoteConfirm,
        bNoHover, bNoTrackingReentryClick, bTapped, bOnce);
}

void UCarSpatialConfigurator::CheckMRVehicleGrab()
{
    const FBox Bounds = GetMRVehicleBounds();
    if (!bMixedReality || !MixedRealityTransform || !Bounds.IsValid)
    {
        return;
    }
    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FVector Forward = Camera->GetForwardVector().GetSafeNormal2D();
    const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
    const double Units = GetWorld()->GetWorldSettings()->WorldToMeters;
    const FVector Grip = Eye + (Forward * .45 - FVector::UpVector * .22) * Units;
    const FVector LeftStart = Grip - Right * (.16 * Units);
    const FVector RightStart = Grip + Right * (.16 * Units);
    const FVector Move = (Right * .15 + Forward * .10 + FVector::UpVector * .12) * Units;
    const auto AimAtCar = [&]
    {
        return (GetMRVehicle()->GetActorTransform().TransformPosition(Bounds.GetCenter()) - Eye).GetSafeNormal();
    };
    const auto Input = [&](const FVector& Aim, uint8 Pinches, const FVector& Left, const FVector& Right, uint8 Tracked = 3, float Step = .016f)
    {
        FXRHandTrackingState Hands[2];
        const FVector Positions[] = {Left, Right};
        for (int32 Index = 0; Index < 2; ++Index)
        {
            if (Tracked & (1 << Index))
            {
                Hands[Index].bValid = true;
                Hands[Index].TrackingStatus = ETrackingStatus::Tracked;
                Hands[Index].HandKeyLocations.Init(Positions[Index], EHandKeypointCount);
                Hands[Index].HandKeyLocations[ThumbTip] += FVector::UpVector * ((Pinches & (1 << Index)) ? .012 : .075) * Units;
            }
        }
        ProcessHandInput(Eye, Aim, Hands[0], Hands[1], false, Step);
    };

    const bool bMenuWasOpen = bWorldPanelsRequested;
    bWorldPanelsRequested = false;
    RecallPanels();
    CloseWristMenu();
    SetMRVehicleScale(0.65);
    const FVector Start = MixedRealityTransform->GetLocation();
    Input(-Forward, 0, LeftStart, RightStart);
    Input(-Forward, 2, LeftStart, RightStart);
    const bool bMissIgnored = !MRVehicleGrab;
    const FVector Aim = AimAtCar();
    Input(Aim, 0, LeftStart, RightStart);
    Input(Aim, 2, LeftStart, RightStart);
    const FVector JoiningGrip = RightStart + Move * .5;
    Input(-Forward, 2, LeftStart, JoiningGrip, 3, .10f);
    const bool bInitialHold = MRVehicleGrab && MixedRealityTransform->GetLocation().Equals(Start, .01);
    Input(-Forward, 3, JoiningGrip, JoiningGrip);
    Input(-Forward, 3, JoiningGrip + Move * .2, JoiningGrip + Move * .2);
    const bool bCloseHandsHeld = MRVehicleGrab && MRVehicleGrab->HandSpan == 0 && MixedRealityTransform->GetLocation().Equals(Start, .01);
    Input(-Forward, 3, LeftStart, JoiningGrip);
    const bool bStableJoin = bInitialHold && bCloseHandsHeld && MRVehicleGrab && MRVehicleGrab->HandSpan > 0 &&
        MixedRealityTransform->GetLocation().Equals(Start, .01);
    Input(-Forward, 0, LeftStart, RightStart);

    Input(Aim, 2, LeftStart, RightStart);
    const bool bGrabbed = MRVehicleGrab.IsSet();
    Input(-Forward, 2, LeftStart, RightStart, 3, .22f);
    Input(-Forward, 2, LeftStart, RightStart + Move);
    const FVector Moved = MixedRealityTransform->GetLocation();
    const bool bMoved = FVector::Dist2D(Moved, Start) >= .12 * Units && FMath::IsNearlyEqual(Moved.Z, Start.Z);

    const FVector LeftNow = LeftStart + Move;
    const FVector RightNow = RightStart + Move;
    const FVector HandCenter = (LeftNow + RightNow) * .5;
    const double StartYaw = MixedRealityTransform->Rotator().Yaw;
    const TOptional<FVector> Axle = Drive ? Drive->GetAxleMidpoint() : TOptional<FVector>();
    const auto WorldAxle = [&] { return GetMRVehicle()->GetActorTransform().TransformPosition(Axle.Get(FVector::ZeroVector)); };
    const FVector StartAxle = WorldAxle();
    double MaxAxleDrift = 0;
    const auto RelativeYaw = [&] { return FMath::FindDeltaAngleDegrees(StartYaw, MixedRealityTransform->Rotator().Yaw); };
    const auto TurnHands = [&](double Degrees, double HalfSpan)
    {
        const FVector Offset = Right.RotateAngleAxis(Degrees, FVector::UpVector) * (HalfSpan * Units);
        Input(-Forward, 3, HandCenter - Offset, HandCenter + Offset);
        MaxAxleDrift = FMath::Max(MaxAxleDrift, FVector::Dist2D(WorldAxle(), StartAxle));
    };
    Input(-Forward, 3, LeftNow, RightNow);
    const bool bJoinedWithoutJump = MRVehicleGrab && MRVehicleGrab->HandSpan > 0 &&
        FMath::IsNearlyEqual(GetMRVehicleScale(), 0.65) && FMath::IsNearlyZero(RelativeYaw(), .1);
    TurnHands(60.0, .16);
    const bool bRotatedRight = FMath::IsNearlyEqual(RelativeYaw(), 60.0, .1) &&
        FMath::IsNearlyEqual(GetMRVehicleScale(), .65) && MixedRealityTransform->GetLocation().Equals(Moved, .01);
    TurnHands(-55.0, .16);
    const bool bRotatedLeft = FMath::IsNearlyEqual(RelativeYaw(), -55.0, .1) && FMath::IsNearlyEqual(GetMRVehicleScale(), .65);
    TurnHands(-175.0, .16);
    const double YawBeforeWrap = RelativeYaw();
    TurnHands(-185.0, .16);
    const bool bWrapped = FMath::IsNearlyEqual(RelativeYaw(), 175.0, .1) &&
        FMath::IsNearlyEqual(FMath::FindDeltaAngleDegrees(YawBeforeWrap, RelativeYaw()), -10.0, .1);
    const FVector VerticalOffset = FVector::UpVector * (.16 * Units);
    Input(-Forward, 3, HandCenter - VerticalOffset, HandCenter + VerticalOffset);
    const bool bVerticalHeld = FMath::IsNearlyEqual(RelativeYaw(), 175.0, .1);
    TurnHands(0.0, .16);
    const bool bReacquired = bVerticalHeld && FMath::IsNearlyEqual(RelativeYaw(), 175.0, .1);
    TurnHands(-130.0, .24);
    const bool bEnlarged = GetMRVehicleScale() > .93 && FMath::IsNearlyEqual(RelativeYaw(), 45.0, .1);
    TurnHands(-130.0, .09);
    const bool bShrunk = GetMRVehicleScale() < .40 && MixedRealityTransform->GetLocation().Equals(Moved, .01) &&
        FMath::IsNearlyEqual(RelativeYaw(), 45.0, .1);
    const double ShrunkSize = GetMRVehicleScale();
    Input(-Forward, 1, LeftNow, RightNow);
    const bool bHandoff = MRVehicleGrab && MRVehicleGrab->Hand == 0 && FMath::IsNearlyEqual(GetMRVehicleScale(), ShrunkSize) &&
        MixedRealityTransform->GetLocation().Equals(Moved, .01) && FMath::IsNearlyEqual(RelativeYaw(), 45.0, .1);
    Input(-Forward, 1, LeftNow + Move * .4, RightNow, 3, .05f);
    const bool bStableRelease = MixedRealityTransform->GetLocation().Equals(Moved, .01);
    Input(-Forward, 1, LeftNow, RightNow, 3, .22f);
    Input(-Forward, 1, LeftNow + Forward * (.10 * Units), RightNow);
    const FVector HandedOff = MixedRealityTransform->GetLocation();
    Input(-Forward, 0, LeftNow, RightNow, 0);
    const bool bLossHeldPosition = !MRVehicleGrab && FVector::Dist2D(Moved, HandedOff) > .07 * Units &&
        MixedRealityTransform->GetLocation().Equals(HandedOff, .01) && FMath::IsNearlyEqual(RelativeYaw(), 45.0, .1);

    const FVector ControllerAim = AimAtCar();
    const bool bControllerGrabbed = BeginMRVehicleGrab(Eye, ControllerAim, INDEX_NONE, Eye);
    if (bControllerGrabbed)
    {
        MoveMRVehicleGrab(MRVehicleGrab->FirstGrip + Right * (.08 * Units));
        ReleaseControllerDrag();
    }
    const bool bControllerReleased = bControllerGrabbed && !MRVehicleGrab &&
        FVector::Dist2D(HandedOff, MixedRealityTransform->GetLocation()) > .05 * Units;
    const FVector Floor = MixedRealityTransform->GetLocation();
    SetMRVehicleScale(0.0);
    const bool bMin = FMath::IsNearlyEqual(GetMRVehicleScale(), .15);
    SetMRVehicleScale(2.0);
    const bool bMax = FMath::IsNearlyEqual(GetMRVehicleScale(), 1.50);
    SetMRVehicleScale(1.0);
    const bool bReset = FMath::IsNearlyEqual(GetMRVehicleScale(), 1.0) && MixedRealityTransform->GetLocation().Equals(Floor, .01);
    const FVector StepAxle = WorldAxle();
    RotateMRVehicle(15.0);
    const bool bStepRight = FMath::IsNearlyEqual(RelativeYaw(), 60.0, .1) && FVector::Dist2D(WorldAxle(), StepAxle) < .05;
    RotateMRVehicle(-15.0);
    const bool bStepTurn = bStepRight && FMath::IsNearlyEqual(RelativeYaw(), 45.0, .1) &&
        FMath::IsNearlyEqual(GetMRVehicleScale(), 1.0) && MixedRealityTransform->GetLocation().Equals(Floor, .01) &&
        FVector::Dist2D(WorldAxle(), StepAxle) < .05;
    SetMRVehicleScale(.65);
    PlaceVehicleAt(Start);
    const FVector LocalCenter = Bounds.GetCenter();
    const double ActualFloor = GetMRVehicle()->GetActorTransform().TransformPosition(FVector(LocalCenter.X, LocalCenter.Y, Bounds.Min.Z)).Z;
    const bool bGrounded = FMath::IsNearlyEqual(ActualFloor, RoomTrackingOrigin.GetLocation().Z, .1);
    bWorldPanelsRequested = bMenuWasOpen;
    RecallPanels();
    UE_LOG(LogTemp, Display, TEXT("CarSpatial MR gesture model=%s miss=%d grab=%d move=%d join=%d enlarge=%d shrink=%d handoff=%d loss=%d controller=%d range=%d reset=%d floor=%d right=%d left=%d wrap=%d reacquire=%d step=%d delta_yaw=%.1f bounds=%s"),
        IsYu7Comparison() ? TEXT("yu7") : TEXT("a5"), bMissIgnored, bGrabbed, bMoved, bJoinedWithoutJump, bEnlarged, bShrunk,
        bHandoff, bLossHeldPosition, bControllerReleased, bMin && bMax, bReset, bGrounded, bRotatedRight, bRotatedLeft,
        bWrapped, bReacquired, bStepTurn, RelativeYaw(), *Bounds.GetSize().ToString());
    UE_LOG(LogTemp, Display, TEXT("CarSpatial MR pivot model=%s axle=%d join_stable=%d release_stable=%d in_place=%d drift_cm=%.3f"),
        IsYu7Comparison() ? TEXT("yu7") : TEXT("a5"), Axle.IsSet(), bStableJoin, bStableRelease,
        MixedRealityTransform->GetLocation().Equals(Start, .01) && MaxAxleDrift < .05, MaxAxleDrift * 100.0 / Units);
}

void UCarSpatialConfigurator::CheckWindowDrag()
{
    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const double Scale = GetWorld()->GetWorldSettings()->WorldToMeters;
    const FVector Displacement = (Camera->GetRightVector() * 0.10 + FVector::UpVector * 0.12) * Scale;
    const FVector Start = Eye + (Camera->GetForwardVector() * 0.45 - FVector::UpVector * 0.22) * Scale;
    const bool bMenuOpen = bWorldPanelsRequested;
    const bool bVehicleVisible = bVehiclePanelVisible;
    const bool bWeatherVisible = bWeatherPanelVisible;
    const FXRHandTrackingState Untracked;
    FXRHandTrackingState Hand;
    Hand.bValid = true;
    Hand.TrackingStatus = ETrackingStatus::Tracked;
    Hand.HandKeyLocations.Init(Start, EHandKeypointCount);
    UpdateMoveHandles();
    for (UWidgetComponent* Handle : MoveHandles)
    {
        if (!Handle->IsVisible())
        {
            continue;
        }
        auto* Window = CastChecked<UWidgetComponent>(Handle->GetAttachParent());
        const FVector Original = Window->GetComponentLocation();
        const FVector DockOriginal = Panels[3]->GetComponentLocation();
        const FVector Normal = Handle->GetForwardVector();
        const FVector Origin = Handle->GetComponentLocation() + Normal * (0.17 * Scale);
        const FHitResult Hit = TracePanel(Origin, -Normal);
        const auto Pinch = [&](bool bPinch, const FVector& Tip)
        {
            Hand.HandKeyLocations[IndexTip] = Tip;
            Hand.HandKeyLocations[ThumbTip] = Tip + FVector::UpVector * ((bPinch ? 0.012 : 0.075) * Scale);
            ProcessHandInput(Origin, -Normal, Untracked, Hand, false, 1.0f / 60.0f);
        };
        Pinch(false, Start);
        Pinch(true, Start);
        const bool bGrabbed = WindowDrag && WindowDrag->Handle == Handle && WindowDrag->Hand == 1;
        if (!bGrabbed)
        {
            FinishWindowDrag(false);
            UE_LOG(LogTemp, Warning, TEXT("CarSpatial drag %s hit=%d grabbed=0"), *Window->GetName(), Hit.GetComponent() == Handle);
            continue;
        }
        const FTransform DockBefore = Panels[3]->GetComponentTransform();
        for (int32 Frame = 0; Frame < 6; ++Frame)
        {
            Pinch(true, Start + Displacement);
        }
        Pinch(false, Start + Displacement);
        const FVector Placed = Window->GetComponentLocation();
        const bool bDockStable = DockBefore.Equals(Panels[3]->GetComponentTransform(), 0.01);
        const bool bDockFollowed = Window != Panels[3] &&
            (Panels[3]->GetComponentLocation() - DockOriginal).Equals(Placed - Original, 0.1);
        RecallPanels();
        UpdateMenuEntry(true);
        if (Window == WristMenu)
        {
            UpdateWristMenu(1.0f, Untracked);
        }
        UpdateMoveHandles();
        const bool bStayed = !WindowDrag && Window->IsVisible() && PlacedWindows.Contains(Window) &&
            Window->GetComponentLocation().Equals(Placed, 0.01);
        const FVector NewNormal = Handle->GetForwardVector();
        const FVector NewOrigin = Handle->GetComponentLocation() + NewNormal * (0.17 * Scale);
        const FHitResult RegrabHit = TracePanel(NewOrigin, -NewNormal);
        Hand.HandKeyLocations[IndexTip] = Start;
        Hand.HandKeyLocations[ThumbTip] = Start + FVector::UpVector * (0.012 * Scale);
        ProcessHandInput(NewOrigin, -NewNormal, Untracked, Hand, false, 1.0f / 60.0f);
        const bool bRegrabbed = WindowDrag && WindowDrag->Handle == Handle;
        Hand.HandKeyLocations[IndexTip] += Displacement;
        Hand.HandKeyLocations[ThumbTip] += Displacement;
        ProcessHandInput(NewOrigin, -NewNormal, Untracked, Hand, false, 1.0f / 60.0f);
        const FVector BeforeGap = Window->GetComponentLocation();
        ProcessHandInput(NewOrigin, -NewNormal, Untracked, Untracked, false, 1.0f / 60.0f);
        const bool bGapHeld = bRegrabbed && WindowDrag && Window->GetComponentLocation().Equals(BeforeGap, 0.01);
        ProcessHandInput(NewOrigin, -NewNormal, Untracked, Untracked, false, 0.15f);
        const bool bLossPlaced = bRegrabbed && !WindowDrag && Window->GetComponentLocation().Equals(BeforeGap, 0.01);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial drag %s hit=%d grabbed=1 moved=%d placed=%d gap_held=%d loss_placed=%d dock_followed=%d dock_stable=%d click_unchanged=%d regrab_hit=%s"),
            *Window->GetName(), Hit.GetComponent() == Handle, FVector::Dist(Original, Placed) > Scale * 0.045,
            bStayed, bGapHeld, bLossPlaced, bDockFollowed, bDockStable,
            bMenuOpen == bWorldPanelsRequested && bVehicleVisible == bVehiclePanelVisible && bWeatherVisible == bWeatherPanelVisible,
            *GetNameSafe(RegrabHit.GetComponent()));
    }
}

void UCarSpatialConfigurator::CheckCabinControls()
{
    if (!Vehicle || !OutsideSeat.IsSet())
    {
        return;
    }
    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FVector Aim = (HandMenuEntry->GetComponentLocation() - Eye).GetSafeNormal();
    const FXRHandTrackingState Untracked;
    FXRHandTrackingState Hand;
    Hand.bValid = true;
    Hand.TrackingStatus = ETrackingStatus::Tracked;
    Hand.HandKeyLocations.Init(Eye + Camera->GetRightVector() * 30.0 - FVector::UpVector * 25.0, EHandKeypointCount);
    const auto Pinch = [&]
    {
        Hand.HandKeyLocations[ThumbTip] = Hand.HandKeyLocations[IndexTip] + FVector::UpVector * 8.0;
        ProcessHandInput(Eye, Aim, Untracked, Hand);
        Hand.HandKeyLocations[ThumbTip] = Hand.HandKeyLocations[IndexTip] + FVector::UpVector * 1.0;
        ProcessHandInput(Eye, Aim, Untracked, Hand);
    };
    const bool bEntryHit = TracePanel(Eye, Aim).GetComponent() == HandMenuEntry;
    Pinch();
    const bool bOpened = bWorldPanelsRequested && Panels[3]->IsVisible() && Panels[4]->IsVisible();
    Pinch();
    const bool bClosed = !bWorldPanelsRequested && !Panels[3]->IsVisible() && !Panels[4]->IsVisible();
    const bool bEntryStayed = HandMenuEntry->IsVisible() && TracePanel(Eye, Aim).GetComponent() == HandMenuEntry;
    UE_LOG(LogTemp, Display, TEXT("CarSpatial floating menu check hit=%d open=%d close=%d retained=%d"),
        bEntryHit, bOpened, bClosed, bEntryStayed);

    const FVector Center = GetIgnitionPosition();
    const double Scale = GetWorld()->GetWorldSettings()->WorldToMeters;
    Hand.HandKeyLocations[IndexTip] = Center + FVector(0.05, 0.0, 0.04) * Scale;
    UpdateIgnitionTouch(Untracked, Hand);
    Hand.HandKeyLocations[IndexTip].Z = Center.Z;
    UpdateIgnitionTouch(Untracked, Hand);
    const bool bOutsideIgnored = !IsEngineOn();
    Hand.HandKeyLocations[IndexTip] = Center + FVector::UpVector * (0.04 * Scale);
    UpdateIgnitionTouch(Untracked, Hand);
    Hand.HandKeyLocations[IndexTip] = Center;
    UpdateIgnitionTouch(Untracked, Hand);
    const bool bStarted = IsEngineOn();
    const bool bStartAudio = IsValid(EngineTransitionAudio);
    const bool bMarkerVisible = IgnitionMarker->IsVisible();
    FTimerHandle TestTimer;
    GetWorld()->GetTimerManager().SetTimer(TestTimer, FTimerDelegate::CreateWeakLambda(this,
        [this, Hand, Center, Scale, bOutsideIgnored, bStarted, bStartAudio, bMarkerVisible]() mutable
        {
            const FXRHandTrackingState Untracked;
            UpdateIgnitionTouch(Untracked, Hand);
            const bool bHeldOnce = IsEngineOn();
            const bool bIdle = IsValid(EngineIdleAudio) && EngineIdleAudio->IsPlaying();
            Hand.HandKeyLocations[IndexTip] = Center + FVector::UpVector * (0.04 * Scale);
            UpdateIgnitionTouch(Untracked, Hand);
            Hand.HandKeyLocations[IndexTip] = Center;
            UpdateIgnitionTouch(Untracked, Hand);
            UE_LOG(LogTemp, Display, TEXT("CarSpatial ignition check marker=%d side_ignored=%d start=%d start_audio=%d hold=%d idle=%d stop=%d stop_audio=%d"),
                bMarkerVisible, bOutsideIgnored, bStarted, bStartAudio, bHeldOnce, bIdle,
                !IsEngineOn() && !IsValid(EngineIdleAudio), IsValid(EngineTransitionAudio));
        }), 3.4f, false);
}

void UCarSpatialConfigurator::CheckCabinWrist()
{
    ExitSeat();
    CloseWristMenu();
    const TGuardValue<bool> Preview(bWristPreview, true);
    const TGuardValue<bool> RightHand(bWristTestRight, false);
    const auto RaiseLeftWrist = [this]
    {
        FXRHandTrackingState Left, Right;
        FVector Origin = FVector::ZeroVector, Direction = FVector::ForwardVector;
        ReadWristTestHands(Left, Right, Origin, Direction);
        UpdateWristMenu(WristShowDelay + 0.1f, Left);
    };
    const auto IsClosed = [this]
    {
        return WristOwner == INDEX_NONE && !WristMenu->IsVisible()
            && WristMenu->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
    };

    RaiseLeftWrist();
    const bool bOutside = WristOwner == 0 && WristMenu->IsVisible();
    GoToView(DriverViewIndex);
    const bool bClosedOnEntry = OutsideSeat.IsSet() && IsClosed();
    bool SeatsBlocked[3] = {};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(SeatsBlocked); ++Index)
    {
        GoToView(DriverViewIndex + Index);
        RaiseLeftWrist();
        RaiseLeftWrist();
        SeatsBlocked[Index] = OutsideSeat.IsSet() && IsClosed();
    }
    ExitSeat();
    RaiseLeftWrist();
    const bool bRestored = !OutsideSeat.IsSet() && WristOwner == 0 && WristMenu->IsVisible()
        && WristMenu->GetCollisionEnabled() == ECollisionEnabled::QueryOnly;
    CloseWristMenu();

    UE_LOG(LogTemp, Display, TEXT("CarSpatial cabin wrist outside=%d entry_closed=%d driver=%d passenger=%d interior=%d restored=%d"),
        bOutside, bClosedOnEntry, SeatsBlocked[0], SeatsBlocked[1], SeatsBlocked[2], bRestored);
}

void UCarSpatialConfigurator::CheckWristMenu(bool bRight)
{
    CloseWristMenu();
    ShowWristPage(WristHome);
    bWristPreview = false;
    bWristTestRight = bRight;
    WristTestSeconds = 0.0f;
    WristTestClicks = WristTestActions = 0;
    bWristTestOpened = bWristTestLocked = bWristTestFollowed = false;
    bWristTestKeptDuringLoss = bWristTestTouchIgnored = false;
    bWristTestSceneOpened = false;
}

void UCarSpatialConfigurator::ReadWristTestHands(FXRHandTrackingState& Left, FXRHandTrackingState& Right,
    FVector& Origin, FVector& Direction)
{
    const int32 Side = bWristTestRight ? 1 : 0;
    const float Time = WristTestSeconds;
    const bool bThreeActions = bWristTestConfig || bWristTestScene;
    const float PoseEnd = bThreeActions ? 3.2f : 2.35f;
    const float TestEnd = PoseEnd + 0.75f;
    if (!bWristPreview && Time >= TestEnd)
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial wrist check hand=%s opened=%d locked=%d followed=%d clicks=%d actions=%d closed=%d"),
            Side == 0 ? TEXT("left") : TEXT("right"), bWristTestOpened, bWristTestLocked, bWristTestFollowed,
            WristTestClicks, WristTestActions, WristOwner == INDEX_NONE);
        if (Side == 0)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial wrist gaze check occlusion=%d touch_ignored=%d"),
                bWristTestKeptDuringLoss, bWristTestTouchIgnored);
        }
        if (bWristTestConfig)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial wrist configuration test page=%d paint=%d clicks=%d"),
                WristPage, Current.Options[0], WristTestClicks);
        }
        if (bWristTestScene)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial wrist scene check open=%d close=%d clicks=%d"),
                bWristTestSceneOpened, !bWorldPanelsRequested && HandMenuEntry->IsVisible(), WristTestClicks);
        }
        WristTestSeconds = -1.0f;
        if (bWristTestBoth && Side == 0)
        {
            CheckWristMenu(true);
        }
        else
        {
            bWristTestBoth = false;
        }
        return;
    }
    if (!bWristPreview && Time >= PoseEnd)
    {
        return;
    }

    const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
    const FVector Eye = Camera->GetComponentLocation();
    const FVector Forward = FRotator(0, Camera->GetComponentRotation().Yaw, 0).Vector();
    const FVector Rightward = FVector::CrossProduct(FVector::UpVector, Forward);
    const double Scale = GetWorld()->GetWorldSettings()->WorldToMeters;
    const auto SetPose = [&](FXRHandTrackingState& Hand, bool bRight, double Shift)
    {
        const double Sign = bRight ? 1.0 : -1.0;
        const FVector Wrist = Eye + (Forward * 0.47 + Rightward * (Sign * 0.16 + Shift) - FVector::UpVector * 0.29) * Scale;
        Hand.bValid = true;
        Hand.TrackingStatus = ETrackingStatus::Tracked;
        Hand.HandKeyLocations.Init(Wrist, EHandKeypointCount);
        auto& Joints = Hand.HandKeyLocations;
        Joints[PalmJoint] = Wrist + Forward * (Scale * 0.05);
        Joints[static_cast<int32>(EHandKeypoint::IndexProximal)] = Wrist + (Forward * 0.08 - Rightward * Sign * 0.035) * Scale;
        Joints[static_cast<int32>(EHandKeypoint::LittleProximal)] = Wrist + (Forward * 0.08 + Rightward * Sign * 0.035) * Scale;
        Joints[ThumbTip] = Wrist + Rightward * (Scale * 0.09);
    };
    FXRHandTrackingState& OwnerHand = bWristTestRight ? Right : Left;
    FXRHandTrackingState& TouchHand = bWristTestRight ? Left : Right;
    SetPose(OwnerHand, bWristTestRight, !bWristPreview && Time >= 0.75f ? 0.07 : 0.0);
    if (bWristPreview || bWristTestRight || Time < 0.60f)
    {
        return;
    }
    if (!bWristTestOpened && WristOwner == Side && Time < 0.75f)
    {
        bWristTestOpened = true;
        WristTestMenuStart = WristMenu->GetComponentLocation();
    }
    SetPose(TouchHand, !bWristTestRight, 0.0);
    if (Time >= 0.94f && Time < 1.09f)
    {
        Left = FXRHandTrackingState{};
        return;
    }
    if (Time < 1.22f)
    {
        if (Time >= 1.13f)
        {
            bWristTestLocked = WristOwner == Side;
            bWristTestKeptDuringLoss = WristOwner == Side && WristMenu->IsVisible();
            bWristTestFollowed = FVector::Dist(WristMenu->GetComponentLocation(), WristTestMenuStart) > Scale * 0.04;
        }
        return;
    }
    const bool bSecond = Time >= 1.75f;
    const bool bThird = Time >= 2.45f;
    const bool bPressed = (Time >= 1.43f && Time < 1.66f) || (Time >= 2.02f && Time < 2.23f) ||
        (bThreeActions && Time >= 2.72f && Time < 2.93f);
    if (bWristTestScene && Time >= 2.36f && Time < 2.65f)
    {
        bWristTestSceneOpened = bWorldPanelsRequested && Panels[3]->IsVisible();
    }
    const double X = ((bWristTestConfig && (!bSecond || bThird)) || (bWristTestScene && !bSecond)) ? 365.0 : 115.0;
    const double Y = bWristTestScene ? (bSecond ? 90.0 : 242.0)
        : bWristTestConfig ? (bSecond ? 87.0 : 171.0) : (bSecond ? 172.0 : 101.0);
    const FVector Target = WristMenu->GetComponentTransform().TransformPosition(FVector(0, 240.0 - X, 150.0 - Y) * MenuRasterScale);
    Origin = Eye;
    Direction = (Target - Eye).GetSafeNormal();
    FVector Tip = TouchHand.HandKeyLocations[IndexTip];
    if (Time < 1.43f)
    {
        const double Depth = Time >= 1.27f && Time < 1.36f ? 0.002 : 0.035;
        Tip = Target + WristMenu->GetForwardVector() * (Scale * Depth);
    }
    if (Time >= 1.40f && Time < 1.53f && WristTestClicks == 0)
    {
        bWristTestTouchIgnored = true;
    }
    TouchHand.HandKeyLocations[IndexTip] = Tip;
    TouchHand.HandKeyLocations[ThumbTip] = Tip + Rightward * (Scale * (bPressed ? 0.012 : 0.08));
}

#endif

void UCarSpatialConfigurator::RunAction(const TArray<FString>& Args)
{
    if (Args.Num() == 2 && Args[0] == TEXT("model") && (Args[1] == TEXT("yu7") || Args[1] == TEXT("a5")))
    {
        SelectComparisonModel(Args[1] == TEXT("yu7"));
        return;
    }
#if !UE_BUILD_SHIPPING
    if (Args.Num() == 1 && Args[0] == TEXT("windshield-state") && Weather.IsValid())
    {
        Weather->LogWindshieldState();
        return;
    }
    if (Args.Num() == 2 && Args[0] == TEXT("dock-floor-check") && !bMixedReality && !OutsideSeat.IsSet())
    {
        auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
        auto* Dock = Panels[3].Get();
        auto* Handle = MoveHandles.FindByPredicate([Dock](const auto& H) { return H->GetAttachParent() == Dock; });
        if (!Handle) { return; }
        const auto* Route = GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute();
        const auto FloorAt = [&](FVector P) { return Route ? Route->Project(P).Height : ShowroomTransform.GetLocation().Z - FCarDriveRoute::BodyHeightCm; };
        const FVector Eye = Pawn->GetHeadCamera()->GetComponentLocation();
        if (Args[1] == TEXT("low"))
        {
            Pawn->AddActorWorldOffset(FVector::UpVector * (FloorAt(Eye) + 47.0 - Eye.Z));
            PlacedWindows.Remove(Dock);
            RecallPanels();
        }
        else if (Args[1] == TEXT("drag"))
        {
            const FVector Start = (*Handle)->GetComponentLocation();
            BeginWindowDrag(Handle->Get(), Start, INDEX_NONE);
            MoveGrabbedWindow(Start - FVector::UpVector * 220.0, 1.f);
            FinishWindowDrag(true);
        }
        const auto Clearance = [&](UWidgetComponent* Component)
        {
            const FVector2D Half = Component->GetDrawSize() * 0.5;
            double Min = MAX_dbl;
            for (int X : {-1, 1}) for (int Y : {-1, 1})
            {
                const FVector P = Component->GetComponentTransform().TransformPosition(FVector(0, Half.X * X, Half.Y * Y));
                Min = FMath::Min(Min, P.Z - FloorAt(P));
            }
            return Min;
        };
        UE_LOG(LogTemp, Display, TEXT("CarSpatial dock floor %s visible=%d dock_cm=%.2f handle_cm=%.2f entry_cm=%.2f placed=%d"),
            *Args[1], Dock->IsVisible(), Clearance(Dock), Clearance(Handle->Get()), Clearance(HandMenuEntry), PlacedWindows.Contains(Dock));
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("explode-state"))
    {
        if (IsExplodedViewOpen())
        {
            ExplodedView->LogState();
        }
        else
        {
            UE_LOG(LogTemp, Display, TEXT("CarExploded state open=0 restored=%d"), Vehicle && !Vehicle->IsHidden());
        }
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("guide-state"))
    {
        if (Guide) { Guide->LogState(); }
        else { UE_LOG(LogTemp, Display, TEXT("CarGuide state open=0 busy=0 listening=0 answer=0 online=0")); }
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("guide-listen") && IsGuideOpen())
    {
        AskGuide(INDEX_NONE, true);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("guide-layout-check") && IsGuideOpen())
    {
        const FVector2D Size = Panels[ViewPanelIndex]->GetDrawSize() / MenuRasterScale;
        UE_LOG(LogTemp, Display, TEXT("CarGuide layout width=%.0f height=%.0f"), Size.X, Size.Y);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("flow-back"))
    {
        Back();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("flow-state"))
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial flow dock=%d vehicle=%d views=%d option_panels=%d guide=%d exploded=%d tools=%d confirmation=%d map=%d weather=%d seat=%d route_preview=%d route=%d"),
            Panels[3]->IsVisible(), bVehiclePanelVisible && Panels[4]->IsVisible() && !bWeatherPanelVisible && !bDriveMapPanelVisible && !ShowsExplodedControls(),
            bViewPanelVisible && Panels[ViewPanelIndex]->IsVisible() && !IsGuideOpen(),
            int32(Panels[0]->IsVisible()) + int32(Panels[1]->IsVisible()) + int32(Panels[2]->IsVisible()),
            IsGuideOpen(), IsExplodedViewOpen(), bDockToolsOpen, static_cast<int32>(DriveConfirmation),
            bDriveMapPanelVisible && Panels[4]->IsVisible(), bWeatherPanelVisible && Panels[4]->IsVisible(), OutsideSeat.IsSet(),
            DriveMapPreview, static_cast<int32>(GetWorld()->GetSubsystem<UCarDriveMap>()->GetSelected()));
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("spatial-layout-check"))
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial layout welcome=%d moving=%d weather=%d options=%d paint=%d dock_width=%.0f details_width=%.0f guide_height=%.0f"),
            ShouldShowAudiWelcome(), IsAudiDriving(), bWeatherPanelVisible, AudiOptionsPage, Current.Options[0],
            Panels[3]->GetDrawSize().X / MenuRasterScale, Panels[4]->GetDrawSize().X / MenuRasterScale,
            Panels[ViewPanelIndex]->GetDrawSize().Y / MenuRasterScale);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("glass-ui-check"))
    {
        const FString FontDir = FPaths::ProjectContentDir() / TEXT("CarConfigurator/SpatialGallery/Fonts");
        const bool bFontsOk = IFileManager::Get().FileExists(*(FontDir / TEXT("NotoSansSC-Regular.otf"))) &&
            IFileManager::Get().FileExists(*(FontDir / TEXT("NotoSansSC-Medium.otf"))) &&
            IFileManager::Get().FileExists(*(FontDir / TEXT("NotoSansSC-Bold.otf")));
        int32 GlassBound = 0;
        for (UWidgetComponent* Panel : Panels)
        {
            if (Panel && Panel->GetMaterial(0) == SpatialGlassMaterial)
            {
                ++GlassBound;
            }
        }
        UE_LOG(LogTemp, Display, TEXT("CarSpatial glass_ui fonts=%d glass_mat=%d ray_mat=%d bound=%d/%d handles=%d"),
            bFontsOk, SpatialGlassMaterial != nullptr, SpatialRayMaterial != nullptr,
            GlassBound, Panels.Num(), MoveHandles.Num());
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("bar-spring-check"))
    {
        float PeakScale = 1.0f;
        float SettledHoverScale = 1.0f;
        float ReturnScale = 1.0f;
        float ReturnFocus = 1.0f;
        bool bManualRedrawTracked = false;
        if (!MoveHandles.IsEmpty() && MoveHandles[0])
        {
            UWidgetComponent* Handle = MoveHandles[0];
            if (auto Bar = StaticCastSharedPtr<SWindowMoveDot>(Handle->GetSlateWidget()))
            {
                for (int32 Frame = 0; Frame < 45; ++Frame)
                {
                    Bar->StepSpring(1.0f / 90.0f, true, false);
                    PeakScale = FMath::Max(PeakScale, Bar->GetSpringScale());
                }
                SettledHoverScale = Bar->GetSpringScale();
                DrawInteractionFeedback(Handle);
                bManualRedrawTracked = QuickRedraws.Contains(Handle) && Handle->GetManuallyRedraw();
                for (int32 Frame = 0; Frame < 60; ++Frame)
                {
                    Bar->StepSpring(1.0f / 90.0f, false, false);
                }
                ReturnScale = Bar->GetSpringScale();
                ReturnFocus = Bar->GetFocusAlpha();
                Handle->RequestRedraw();
            }
        }
        UE_LOG(LogTemp, Display, TEXT("CarSpatial bar_spring peak=%.3f hover=%.3f return=%.3f focus=%.3f manual_redraw=%d elastic_ok=%d"),
            PeakScale, SettledHoverScale, ReturnScale, ReturnFocus, bManualRedrawTracked,
            PeakScale > 1.205f && SettledHoverScale > 1.18f && ReturnScale <= 1.005f && ReturnFocus <= 0.01f && bManualRedrawTracked);
        return;
    }
    if (Args.Num() == 4 && Args[0] == TEXT("paint-focus-check") && Panels[0]->IsVisible())
    {
        auto* Panel = Panels[0].Get();
        const FVector Origin = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation();
        const double Y = FCString::Atod(*Args[3]) * MenuRasterScale;
        const auto AimAt = [Panel, Origin, Y](const FString& X)
        {
            const FVector2D Half = Panel->GetDrawSize() * Panel->GetPivot();
            const FVector Local(0, Half.X - FCString::Atod(*X) * MenuRasterScale, Half.Y - Y);
            return (Panel->GetComponentTransform().TransformPosition(Local) - Origin).GetSafeNormal();
        };
        const FVector First = AimAt(Args[1]);
        const FVector Second = AimAt(Args[2]);
        const auto Point = [this, Origin](const FVector& Direction)
        {
            Pointer->SetCustomHitResult(TracePanel(Origin, Direction));
            Pointer->TickComponent(0, LEVELTICK_All, &Pointer->PrimaryComponentTick);
            return InteractiveWidgetUnder(*Pointer);
        };
        const auto FirstWidget = Point(First);
        const double Now = FPlatformTime::Seconds();
        UpdateGazeFeedback(true, Now - 0.075);
        UpdateGazeFeedback(true, Now);
        const auto SecondWidget = Point(Second);
        const auto FirstHint = FirstWidget ? FirstWidget->GetMetaData<FCockpitHintMetadata>() : nullptr;
        const auto SecondHint = SecondWidget ? SecondWidget->GetMetaData<FCockpitHintMetadata>() : nullptr;
        const int32 Before = SpatialConfirmPlayed;
        const FText FirstLabel = FirstHint ? FirstHint->Text : FText();
        const FText SecondLabel = SecondHint ? SecondHint->Text : FText();
        ConfirmPointer(Pointer, Origin, Second, false, true);
        const FText Selected = VariantName(Variants->GetVariantSet(0)->GetVariant(Current.Options[0]), Current.Options[0]);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial paint focus distinct=%d retained=%d once=%d paint=%d"),
            FirstHint && SecondHint && !FirstLabel.EqualTo(SecondLabel), FirstHint && Selected.EqualTo(FirstLabel),
            SpatialConfirmPlayed == Before + 1, Current.Options[0]);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("guide-voice-sample") && IsGuideOpen())
    {
        TArray<uint8> Pcm;
        const bool bSubmitted = FFileHelper::LoadFileToArray(Pcm, *(FPaths::ProjectSavedDir() / TEXT("CarGuideTest.pcm"))) &&
            Guide->SubmitVoiceTest(MoveTemp(Pcm));
        UE_LOG(LogTemp, Display, TEXT("CarGuide voice sample submitted=%d"), bSubmitted);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("explode-gesture-check") && IsExplodedViewOpen())
    {
        FVector Origin, Direction;
        if (!ExplodedView->GetTestRay(Origin, Direction))
        {
            UE_LOG(LogTemp, Display, TEXT("CarExploded gesture pick=0"));
            return;
        }
        const auto Feed = [&](const FVector& Point, bool bPinch)
        {
            FXRHandTrackingState Hand;
            Hand.bValid = true;
            Hand.TrackingStatus = ETrackingStatus::Tracked;
            Hand.HandKeyLocations.Init(Point, EHandKeypointCount);
            Hand.HandKeyLocations[ThumbTip] += FVector::UpVector * (bPinch ? 1.0 : 8.0);
            ProcessHandInput(Origin, Direction, {}, Hand);
        };
        Feed(Origin, false);
        Feed(Origin, true);
        const bool bGrab = ExplodedView->IsDragging();
        const FVector Move = Origin + FVector::UpVector * 30;
        Feed(Move, true);
        Feed(Move, false);
        UE_LOG(LogTemp, Display, TEXT("CarExploded gesture pick=1 grabbed=%d released=%d"),
            bGrab, bGrab && !ExplodedView->IsDragging());
        return;
    }
    if (Args.Num() == 5 && Args[0] == TEXT("cockpit-gaze-check") && IsAudiXRCockpit() &&
        !UsesAudiCockpitTouch() && Args[2].IsNumeric() && Args[3].IsNumeric())
    {
        CheckCockpitGaze(FName(*Args[1]), FVector2D(FCString::Atod(*Args[2]), FCString::Atod(*Args[3])), Args[4] == TEXT("left"));
        return;
    }
    if (Args.Num() == 5 && Args[0] == TEXT("cockpit-touch-check") && UsesAudiCockpitTouch() &&
        Args[2].IsNumeric() && Args[3].IsNumeric())
    {
        CheckCockpitTouch(FName(*Args[1]), FVector2D(FCString::Atod(*Args[2]), FCString::Atod(*Args[3])), Args[4] == TEXT("left"));
        return;
    }
    if (Args.Num() == 1 && (Args[0] == TEXT("rearview-state") || Args[0] == TEXT("rearview-photo")))
    {
        const TCHAR* Names[] = {TEXT("center"), TEXT("left"), TEXT("right")};
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(MirrorViews); ++Index)
        {
            const FMirrorView& View = MirrorViews[Index];
            auto* Capture = View.Capture.Get();
            UE_LOG(LogTemp, Display, TEXT("CarSpatial rearview state active=%d frames=%d pitch=%.2f speed_kph=%.1f position=%s mirror=%s yaw=%.1f"),
                Capture != nullptr, View.Frames, Capture ? Capture->GetComponentRotation().Pitch : 0.0,
                Drive ? Drive->GetSpeedExactKph() : 0.0, Capture ? *Capture->GetComponentLocation().ToString() : TEXT("none"),
                Names[Index], Capture ? Capture->GetComponentRotation().Yaw : 0.0);
            if (Capture && Args[0] == TEXT("rearview-photo"))
            {
                FImage Pixels;
                if (FImageUtils::GetRenderTargetImage(Capture->TextureTarget, Pixels))
                {
                    const FString Path = FPaths::ScreenShotDir() / FString::Printf(TEXT("Mirror-%s.png"), Names[Index]);
                    IFileManager::Get().MakeDirectory(*FPaths::ScreenShotDir(), true);
                    FImageUtils::SaveImageByExtension(*Path, Pixels);
                }
            }
        }
        return;
    }
    if (Args.Num() == 5 && Args[0] == TEXT("cockpit-lean") && OutsideSeat.IsSet() &&
        Args[1].IsNumeric() && Args[2].IsNumeric() && Args[3].IsNumeric() && Args[4].IsNumeric())
    {
        auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
        const auto* Camera = Pawn->GetHeadCamera();
        const FVector Movement(FCString::Atod(*Args[1]), FCString::Atod(*Args[2]), FCString::Atod(*Args[3]));
        const FRotator Heading(0, Camera->GetComponentRotation().Yaw, 0);
        Pawn->PositionView(Camera->GetComponentLocation() + Heading.RotateVector(Movement),
            Heading.Yaw + FCString::Atod(*Args[4]), true);
        RecallPanels();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit test pose moved=%s yaw=%.1f"), *Movement.ToString(), Heading.Yaw);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("cockpit-layout-check") && OutsideSeat.IsSet() && Vehicle &&
        Panels[3]->IsVisible() && Panels[4]->IsVisible())
    {
        const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
        const FVector Eye = Camera->GetComponentLocation();
        const FVector Forward = -Vehicle->GetActorForwardVector().GetSafeNormal2D();
        const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
        const auto Bounds = [Eye, Forward, Right](const UWidgetComponent* Window)
        {
            FBox2D Angles(ForceInit);
            const FVector2D HalfSize = Window->GetDrawSize() * 0.5;
            for (const double Side : {-1.0, 1.0})
            {
                for (const double Height : {-1.0, 1.0})
                {
                    const FVector Ray = Window->GetComponentTransform().TransformPosition(
                        FVector(0, Side * HalfSize.X, Height * HalfSize.Y)) - Eye;
                    const double Ahead = FVector::DotProduct(Ray, Forward);
                    const double Across = FVector::DotProduct(Ray, Right);
                    Angles += FVector2D(FMath::RadiansToDegrees(FMath::Atan2(Across, Ahead)),
                        FMath::RadiansToDegrees(FMath::Atan2(Ray.Z, FVector2D(Ahead, Across).Size())));
                }
            }
            return Angles;
        };
        const FBox2D Dock = Bounds(Panels[3]);
        const FBox2D Details = Bounds(Panels[4]);
        const FBox2D Entry = Bounds(HandMenuEntry);
        const FVector Direction = (Panels[4]->GetComponentLocation() - Eye).GetSafeNormal();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit layout view=%d map=%d weather=%d gap_deg=%.2f entry_gap_deg=%.2f top_deg=%.2f hit=%d"),
            GalleryViewIndex, bDriveMapPanelVisible, bWeatherPanelVisible, Details.Min.Y - Dock.Max.Y,
            Entry.Min.X - Details.Max.X, Details.Max.Y, TracePanel(Eye, Direction).GetComponent() == Panels[4]);
        return;
    }
    if (Args.Num() == 2 && Args[0] == TEXT("drive-map") && Args[1].IsNumeric())
    {
        const int32 Index = FCString::Atoi(*Args[1]);
        if (Index >= 0 && Index < UE_ARRAY_COUNT(DriveMaps) && SelectDriveMap(DriveMaps[Index]))
        {
            UE_LOG(LogTemp, Display, TEXT("CarDriveMap change ready id=%d model=%s"), Index, IsYu7Comparison() ? TEXT("yu7") : TEXT("a5"));
        }
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("drive-map-panel"))
    {
        ToggleDriveMapPanel();
        UE_LOG(LogTemp, Display, TEXT("CarDriveMap panel open=%d"), bDriveMapPanelVisible);
        return;
    }
    const bool bDriveMapClick = Args.Num() == 3 && Args[0] == TEXT("drive-map-click") && bDriveMapPanelVisible;
    const bool bWheelClick = Args.Num() == 3 && Args[0] == TEXT("wheel-picker-click") && IsAudiWheelView() && Panels[0]->IsVisible();
    const bool bGalleryClick = Args.Num() == 3 && Args[0] == TEXT("gallery-click") && Panels[4]->IsVisible() &&
        (ShowsExplodedControls() || (!bDriveMapPanelVisible && (bVehiclePanelVisible || bWeatherPanelVisible)));
    const bool bViewPanelClick = Args.Num() == 3 && Args[0] == TEXT("view-panel-click") && Panels[ViewPanelIndex]->IsVisible();
    const bool bDockClick = Args.Num() == 3 && Args[0] == TEXT("dock-click") && bWorldPanelsRequested;
    const bool bOptionsClick = Args.Num() == 3 && Args[0] == TEXT("options-click") && Panels[AudiOptionsPage]->IsVisible();
    if ((bDriveMapClick || bGalleryClick || bViewPanelClick || bDockClick || bWheelClick || bOptionsClick) &&
        Args[1].IsNumeric() && Args[2].IsNumeric())
    {
        const int32 Index = bOptionsClick ? AudiOptionsPage : bViewPanelClick ? ViewPanelIndex : (bWheelClick ? 0 : (bDockClick ? 3 : 4));
        UWidgetComponent* Panel = Panels[Index];
        const FVector2D Size = Panel->GetDrawSize();
        const double X = FCString::Atod(*Args[1]) * MenuRasterScale;
        const double Y = FCString::Atod(*Args[2]) * MenuRasterScale;
        const FVector At = Panel->GetComponentTransform().TransformPosition(FVector(0, Size.X * .5 - X, Size.Y * .5 - Y));
        const FVector Towards = Panel->GetForwardVector();
        const FVector Start = bWheelClick ? CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation() : At + Towards * 24;
        const FVector Direction = (At - Start).GetSafeNormal();
        const bool bHit = TracePanel(Start, Direction).GetComponent() == Panel;
        if (bHit)
        {
            ConfirmPointer(Pointer, Start, Direction);
        }
        if (bOptionsClick)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial options click hit=%d page=%d paint=%d"), bHit, AudiOptionsPage, Current.Options[0]);
        }
        else if (bWheelClick)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial wheel picker hit=%d selected=%d"), bHit, Current.Options[WheelOptionGroup]);
        }
        else if (bDriveMapClick)
        {
            UE_LOG(LogTemp, Display, TEXT("CarDriveMap panel click hit=%d preview=%d selected=%d"),
                bHit, DriveMapPreview, static_cast<int32>(GetWorld()->GetSubsystem<UCarDriveMap>()->GetSelected()));
        }
        else if (bDockClick)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial dock click hit=%d vehicle=%d map=%d weather=%d mr=%d"),
                bHit, bVehiclePanelVisible, bDriveMapPanelVisible, bWeatherPanelVisible, bMixedReality);
        }
        else if (bViewPanelClick)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial view window click hit=%d view=%d"), bHit, GalleryViewIndex);
        }
        else
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial gallery click hit=%d views=0 weather=%d"), bHit, bWeatherPanelVisible);
        }
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("view-panel"))
    {
        ToggleViewPanel();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("split-panel-state"))
    {
        const FVector Eye = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation();
        const auto Hittable = [this, &Eye](UWidgetComponent* Panel)
        {
            return Panel->IsVisible() && TracePanel(Eye, (Panel->GetComponentLocation() - Eye).GetSafeNormal()).GetComponent() == Panel;
        };
        UWidgetComponent* Operations = Panels[4];
        UWidgetComponent* ViewsPanel = Panels[ViewPanelIndex];
        UE_LOG(LogTemp, Display, TEXT("CarSpatial split panels operations=%d views=%d ops_hit=%d views_hit=%d ops_placed=%d views_placed=%d seat=%d view=%d"),
            Operations->IsVisible() && bVehiclePanelVisible && !bWeatherPanelVisible && !bDriveMapPanelVisible,
            ViewsPanel->IsVisible(), Hittable(Operations), Hittable(ViewsPanel), PlacedWindows.Contains(Operations),
            PlacedWindows.Contains(ViewsPanel), OutsideSeat.IsSet(), GalleryViewIndex);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("view-layout-check") && UsesAudiExteriorLayout())
    {
        const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
        const FVector Eye = Camera->GetComponentLocation();
        const FTransform Car = Vehicle->GetActorTransform();
        const FVector PreviewEye = ShowroomTransform.TransformPosition(Car.InverseTransformPosition(Eye));
        const FVector PreviewForward = ShowroomTransform.TransformVectorNoScale(Car.InverseTransformVectorNoScale(Camera->GetForwardVector()));
        int32 Visible = 0, Clear = 0, Clickable = 0;
        for (int32 Index = 0; Index <= Panels.Num(); ++Index)
        {
            const UWidgetComponent* Window = Index == Panels.Num() ? HandMenuEntry.Get() : Panels[Index].Get();
            if (!Window->IsVisible())
            {
                continue;
            }
            const FVector Center = Window->GetComponentLocation();
            Visible |= 1 << Index;
            Clear |= (FitAudiExteriorWindow(Window, Eye, Center, Window->GetComponentRotation(), Window->GetComponentScale().X) >= 0.998) << Index;
            Clickable |= (TracePanel(Eye, (Center - Eye).GetSafeNormal()).GetComponent() == Window) << Index;
        }
        UE_LOG(LogTemp, Display, TEXT("CarSpatial exterior layout view=%d x=%.1f y=%.1f z=%.1f yaw=%.1f panels=%d clear=%d click=%d"),
            GalleryViewIndex, PreviewEye.X, PreviewEye.Y, PreviewEye.Z, PreviewForward.Rotation().Yaw, Visible, Clear, Clickable);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("road-layout-check"))
    {
        GetWorld()->GetSubsystem<UCarDriveMap>()->LogRoadValidation();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("traffic-state"))
    {
        GetWorld()->GetSubsystem<UCarDriveMap>()->LogTrafficState();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("traffic-fleet-check"))
    {
        GetWorld()->GetSubsystem<UCarDriveMap>()->LogFleetValidation();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("traffic-resume"))
    {
        GetWorld()->GetSubsystem<UCarDriveMap>()->ResumeTraffic();
        return;
    }
    if (Args.Num() == 2 && Args[0] == TEXT("traffic-inspect") && Args[1].IsNumeric() && Drive && Drive->IsParked())
    {
        const int32 Kind = FCString::Atoi(*Args[1]);
        const auto Pose = GetWorld()->GetSubsystem<UCarDriveMap>()->InspectTraffic(Kind);
        if (Pose)
        {
            const FVector Center = Pose->GetLocation();
            const double Zoom = Kind == 2 ? 1.61 : 1.0;
            const FVector Eye = Center + (Pose->GetUnitAxis(EAxis::X) * 520.0 + Pose->GetUnitAxis(EAxis::Y) * 460.0) * Zoom +
                FVector::UpVector * (Kind == 2 ? 217.0 : 140.0);
            CastChecked<ACarShowroomVRPawn>(GetOwner())->PositionView(Eye, (Center - Eye).Rotation().Yaw, true);
            UE_LOG(LogTemp, Display, TEXT("CarDriveMap traffic inspect kind=%d"), Kind);
        }
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("drive-route-state") && Drive && Vehicle)
    {
        const auto* Map = GetWorld()->GetSubsystem<UCarDriveMap>();
        const FCarDriveRoute* Route = Map->GetRoute();
        const FVector Location = Vehicle->GetActorLocation();
        const FCarRoadProjection Road = Route ? Route->Project(Location) : FCarRoadProjection{};
        const double Apron = Route && Road.Distance >= Route->Length() - .1 ?
            FMath::Max(0.0, (Location - Route->Samples.Last().Center) | Route->Samples.Last().Tangent.GetSafeNormal2D()) / 100.0 : 0.0;
        UE_LOG(LogTemp, Display, TEXT("CarDriveMap state id=%d parked=%d active=%d trip_m=%.1f speed_kph=%.1f offset_m=%.2f altitude_m=%.2f pitch=%.2f progress_m=%.1f tunnel=%d headlights=%d arrival=%d apron_m=%.1f"),
            static_cast<int32>(Map->GetSelected()), Drive->IsParked(), Drive->HasRoute(), Drive->GetTripKm() * 1000,
            Drive->GetSpeedExactKph(), Road.Offset / 100, (Location.Z - ShowroomTransform.GetLocation().Z) / 100,
            Vehicle->GetActorRotation().Pitch, Route ? (Road.Distance - FCarDriveRoute::StagingCm) / 100.0 : 0.0,
            bInRoadTunnel, Cabin && Cabin->AreHeadlightsOn(), Drive->HasReachedRoadEnd(), Apron);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("navigation-state"))
    {
        GetWorld()->GetSubsystem<UCarInfotainment>()->LogNavigation();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("cockpit-ui-state"))
    {
        const bool bSharedVisible = Panels[4]->IsVisible();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit UI seat=%d controls=%d interior=%d views=%d outside_options=%d roof=%d busy=%d trim=%d leather=%d seat_type=%d weather=%d preset=%d wheel=%d right_only=%d"),
            IsAudiXRCockpit(), bSharedVisible && bVehiclePanelVisible && !bCabinInteriorVisible && !bWeatherPanelVisible,
            bSharedVisible && bCabinInteriorVisible, Panels[ViewPanelIndex]->IsVisible(),
            Panels[0]->IsVisible() || Panels[1]->IsVisible() || Panels[2]->IsVisible(),
            (OpenVehicleActions & (1u << RoofActionIndex)) != 0, IsRoofAnimating(),
            Current.Options.IsValidIndex(2) ? Current.Options[2] : INDEX_NONE,
            Current.Options.IsValidIndex(3) ? Current.Options[3] : INDEX_NONE,
            Current.Options.IsValidIndex(4) ? Current.Options[4] : INDEX_NONE,
            bSharedVisible && bWeatherPanelVisible, Weather.IsValid() ? Weather->GetSelectedIndex() : INDEX_NONE,
            Drive && Drive->HasWheelGrip(), Drive && Drive->IsAudiSteeringWithRightHandOnly());
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("cockpit-hint-check") && IsAudiXRCockpit() && Cabin && Drive)
    {
        const FVector Eye = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera()->GetComponentLocation();
        const auto AimAt = [&](const FVector& Point)
        {
            const FVector Aim = (Point - Eye).GetSafeNormal();
            UpdateCockpitHint(Eye, -Aim, 1.0);
            UpdateCockpitHint(Eye, Aim, 2.0);
            const bool bImmediate = IgnitionMarker->IsVisible();
            UpdateCockpitHint(Eye, Aim, 2.5);
            return !bImmediate && IgnitionMarker->IsVisible() && IgnitionLeader->IsVisible();
        };
        const bool bIgnition = AimAt(GetIgnitionPosition()) && PendingCockpitHint == TEXT("Ignition");
        const FTransform Car = Vehicle->GetActorTransform();
        const bool bWheel = AimAt(Car.TransformPosition(Drive->WheelCenter() + FVector(0, 17.0, 0))) && PendingCockpitHint == TEXT("Wheel");
        const bool bSelector = AimAt(Car.TransformPosition(Drive->SelectorCenter())) && PendingCockpitHint == TEXT("Selector");
        uint32 VisibleControls = 0;
        Cabin->VisitControls([&](ECarCabinControl Control, const FVector& Point, double)
        {
            if (AimAt(Point))
            {
                VisibleControls |= 1u << static_cast<uint8>(Control);
            }
        });
        UpdateCockpitHint(Eye, -FVector::UpVector, 3.0);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit hints ignition=%d switches=%u clears=%d wheel=%d selector=%d"),
            bIgnition, VisibleControls, !IgnitionMarker->IsVisible(), bWheel, bSelector);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("drive-session-state") && Drive && Vehicle)
    {
        const auto* Trunk = FindFProperty<FBoolProperty>(Vehicle->GetClass(), TEXT("isTrunkOpen"));
        auto& Timers = GetWorld()->GetTimerManager();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial drive session engine=%d gear=%d rpm=%.0f seat=%d actions=%d left_window=%d right_window=%d trunk=%d roof_busy=%d rear_pending=%d benchmark=%d dilation=%.2f idle=%d transition=%d pending_route=%d"),
            IsEngineOn(), int32(Drive->GetGear()), Drive->GetEngineRPM(), OutsideSeat.IsSet(), OpenVehicleActions,
            Cabin && Cabin->IsWindowLowered(false), Cabin && Cabin->IsWindowLowered(true), Trunk && Trunk->GetPropertyValue_InContainer(Vehicle),
            IsRoofAnimating(), bResettingDriveRear, !BenchmarkRoute.IsEmpty(), GetWorld()->GetWorldSettings()->GetEffectiveTimeDilation(),
            IsValid(EngineIdleAudio) && EngineIdleAudio->IsPlaying(), IsValid(EngineTransitionAudio) && EngineTransitionAudio->IsPlaying(),
            Timers.IsTimerActive(PrepareDriveRouteTimer));
        GetWorld()->GetSubsystem<UCarInfotainment>()->LogDriveSession();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("drive-restart"))
    {
        RestartDriveAtStart();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("ui-back"))
    {
        Back();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial back state seated=%d map_open=%d engine=%d"),
            OutsideSeat.IsSet(), bDriveMapPanelVisible, IsEngineOn());
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("mr-grab-check"))
    {
        CheckMRVehicleGrab();
        return;
    }
    if ((Args.Num() == 1 || (Args.Num() == 2 && Args[1].IsNumeric())) && Args[0] == TEXT("mr-grab-preview") && bMixedReality)
    {
        const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
        const FVector Forward = Camera->GetForwardVector().GetSafeNormal2D();
        const double Distance = Args.Num() == 2 ? FMath::Clamp(FCString::Atod(*Args[1]), 2.0, 7.0) : 3.0;
        PlaceVehicleAt(Camera->GetComponentLocation() + Forward * (Distance * GetWorld()->GetWorldSettings()->WorldToMeters));
        SetMRVehicleScale(.65);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("mr-pose-check") && Vehicle)
    {
        const AActor* Car = GetMRVehicle();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial MR pose mode=%s scale=%.2f base=%d yaw=%.1f location=%s"),
            bMixedReality ? TEXT("MR") : TEXT("VR"),
            Car->GetActorScale3D().X / ShowroomTransform.GetScale3D().X,
            Car->GetActorTransform().Equals(ShowroomTransform, .01), Car->GetActorRotation().Yaw,
            *MixedRealityTransform.Get(ShowroomTransform).GetLocation().ToString());
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("window-drag-check"))
    {
        CheckWindowDrag();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("window-reset-check"))
    {
        const int32 Count = PlacedWindows.Num();
        RecallWindowLayout();
        UpdateMenuEntry(true);
        UpdateMoveHandles();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial drag reset count=%d cleared=%d"), Count, PlacedWindows.IsEmpty() && !WindowDrag);
        return;
    }
    if (Args.Num() == 2 && Args[0] == TEXT("menu-readability-check") &&
        (Args[1] == TEXT("near") || Args[1] == TEXT("far")) && !OutsideSeat.IsSet())
    {
        const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
        const FVector Eye = Camera->GetComponentLocation();
        const FVector Direction = (Camera->GetForwardVector() - Camera->GetUpVector() * 0.10).GetSafeNormal();
        const double Near = 1.65 * GetWorld()->GetWorldSettings()->WorldToMeters;
        const double Distance = Args[1] == TEXT("far") ? Near * 2.0 : Near;
        UWidgetComponent* Window = Panels[3];
        bWorldPanelsRequested = true;
        bCabinPanelsCollapsed = true;
        PlacedWindows.Remove(Window);
        RecallPanels();
        const double BaseScale = Window->GetComponentScale().X;
        Window->SetWorldLocationAndRotation(Eye + Direction * Near, (-Direction).Rotation());
        SetWindowReadabilityReference(Window, Eye, BaseScale);
        PlacedWindows.Add(Window);
        Window->SetWorldLocation(Eye + Direction * Distance);
        UpdateWindowReadability(Eye);
        UpdateMoveHandles();
        const FVector2D DrawSize = Window->GetDrawSize();
        const double Width = DrawSize.X * Window->GetComponentScale().Y;
        const double Angle = FMath::RadiansToDegrees(2.0 * FMath::Atan(0.5 * Width / Distance));
        UE_LOG(LogTemp, Display, TEXT("CarSpatial menu clarity range=%s distance_cm=%.1f target=%dx%d angle_deg=%.2f grow=%.2f hit=%d"),
            *Args[1], Distance, static_cast<int32>(DrawSize.X), static_cast<int32>(DrawSize.Y),
            Angle, Window->GetComponentScale().X / BaseScale, TracePanel(Eye, Direction).GetComponent() == Window);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("audi-console-camera") && bDriverSeated && Drive == AudiDrive && Drive->IsParked())
    {
        auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
        const FTransform Original = Pawn->GetActorTransform();
        const UCameraComponent* Camera = Pawn->GetHeadCamera();
        const FVector Eye = Vehicle->GetActorTransform().TransformPosition(
            ShowroomTransform.InverseTransformPosition(FVector(30, -139, 119)));
        const FVector Target = Vehicle->GetActorTransform().TransformPosition(
            ShowroomTransform.InverseTransformPosition(FVector(-2, -96, 61)));
        Pawn->SetActorRotation((Target - Eye).Rotation().Quaternion() * Camera->GetComponentQuat().Inverse() * Pawn->GetActorQuat());
        Pawn->AddActorWorldOffset(Eye - Camera->GetComponentLocation());
        FTimerHandle Restore;
        GetWorld()->GetTimerManager().SetTimer(Restore, FTimerDelegate::CreateWeakLambda(Pawn, [Pawn, Original]
        {
            Pawn->SetActorTransform(Original);
        }), 6.0f, false);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("audi-radio-check"))
    {
        GetWorld()->GetSubsystem<UCarInfotainment>()->CheckMusic();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("ui-audio-check"))
    {
        CheckSpatialFeedback();
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("drive-ux-check") && Vehicle && AudiDrive)
    {
        // 1. Audi physical + Vision Pro gaze-pinch gear selector + Drive Mode validation
        SelectComparisonModel(false);
        SelectDriveMap(ECarDriveMap::Showroom);
        GoToView(DriverViewIndex);
        if (!IsEngineOn())
        {
            RunVehicleAction(IgnitionActionIndex);
        }
        UpdateAudiGearSelector();
        const bool bGearSelectorVisible = AudiGearSelector && AudiGearSelector->IsVisible();
        const FVector SelectorAimStart = AudiGearSelector
            ? AudiGearSelector->GetComponentLocation() + AudiGearSelector->GetForwardVector() * 40.0
            : FVector::ZeroVector;
        const bool bGearSelectorHit = AudiGearSelector &&
            TracePanel(SelectorAimStart, -AudiGearSelector->GetForwardVector()).GetComponent() == AudiGearSelector;
        const bool bGazeShiftPRND = SelectDriveGear(ECarDriveGear::Reverse) && Drive->GetGear() == ECarDriveGear::Reverse
            && SelectDriveGear(ECarDriveGear::Neutral) && Drive->GetGear() == ECarDriveGear::Neutral
            && SelectDriveGear(ECarDriveGear::Drive) && Drive->GetGear() == ECarDriveGear::Drive
            && SelectDriveGear(ECarDriveGear::Park) && Drive->IsParked();
        Drive->SetDriveMode(ECarDriveMode::Comfort);
        const bool bModeComfort = Drive->GetDriveModeTopSpeedKph() == 70;
        Drive->SetDriveMode(ECarDriveMode::Sport);
        SelectDriveGear(ECarDriveGear::Drive);
        const bool bModeSport = Drive->GetDriveModeTopSpeedKph() == 110 && Drive->GetInstrumentGear().ToString().StartsWith(TEXT("S"));
        SelectDriveGear(ECarDriveGear::Park);
        Drive->SetDriveMode(ECarDriveMode::Standard);
        const bool bDriveModesOk = bModeComfort && bModeSport && Drive->GetDriveModeTopSpeedKph() == 90;
        Drive->ReturnToShowroom(GetOwner());
        const bool bPhysicalValidate = Drive->Validate(IsEngineOn(), [] {});

        // 2. Oncoming traffic warning + crash protection + one-click lane recovery
        SelectDriveMap(ECarDriveMap::SaltLake);
        GoToView(DriverViewIndex);
        if (!IsEngineOn())
        {
            RunVehicleAction(IgnitionActionIndex);
        }
        auto* Maps = GetWorld()->GetSubsystem<UCarDriveMap>();
        const FCarDriveRoute* Route = Maps ? Maps->GetRoute() : nullptr;
        bool bOncomingWarned = false;
        bool bCrashTriggered = false;
        bool bCrashHazardOn = false;
        bool bCrashCardVisible = false;
        bool bRecoveredCleanly = false;
        if (Maps && Route)
        {
            SelectDriveGear(ECarDriveGear::Drive);
            const FCarRoadSample Row = Route->Sample(FCarDriveRoute::StagingCm + 2800.0);
            const FVector Forward = Row.Tangent.GetSafeNormal2D();
            const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward).GetSafeNormal();
            FVector OncomingPos = Row.Center - Side * (FCarDriveRoute::LaneWidthCm * 0.5);
            OncomingPos.Z += FCarDriveRoute::BodyHeightCm;
            const FTransform OncomingPose(FRotationMatrix::MakeFromXZ(-Forward, FVector::UpVector).ToQuat(), OncomingPos);
            Vehicle->SetActorTransform(OncomingPose, false, nullptr, ETeleportType::TeleportPhysics);
            Maps->Tick(0.05f);
            bOncomingWarned = Maps->IsOncomingWarningActive();

            // Drive forward in oncoming lane until hitting oncoming traffic
            const FCarKeyboardDrive Throttle{0.0f, true, false};
            for (int32 Frame = 0; Frame < 420 && !Drive->IsCrashActive(); ++Frame)
            {
                Maps->Tick(1.0f / 30.0f);
                Drive->Update(1.0f / 30.0f, true, {}, {}, false, &Throttle);
            }
            if (Drive->ConsumeCrashTriggered())
            {
                const bool bSevere = Drive->IsLastCrashSevere();
                if (Cabin)
                {
                    Cabin->SetHazardLights(true);
                    if (bSevere)
                    {
                        Cabin->TriggerSevereCrashEffects();
                        Cabin->Update(0.05f, true);
                        Cabin->Update(1.50f, true);
                    }
                }
                Maps->TriggerDamagedTrafficCar(Vehicle->GetActorLocation(), bSevere);
                ShowDriveEventCard(static_cast<uint8>(EDriveEventCard::Crash));
                // Force-paint every crash UWidgetComponent (WindshieldCrack, AirbagDust, SmokePuffs, DriveEventCard) to catch any Slate brush lifetime bugs.
                for (TObjectIterator<UWidgetComponent> It; It; ++It)
                {
                    if (It->GetWorld() == GetWorld() && It->IsVisible())
                    {
                        It->UpdateWidget();
                    }
                }
            }
            bCrashTriggered = Drive->IsCrashActive() && Drive->IsParked() && Drive->GetCollisionCount() >= 1 && Drive->IsLastCrashSevere();
            bCrashHazardOn = Cabin && Cabin->AreHazardLightsOn() && Cabin->IsAirbagDeployed() && Cabin->IsWindshieldCracked() && Maps->HasDamagedTrafficVisuals();
            const FVector DriverEyeWorld = Vehicle->GetActorTransform().TransformPosition(
                ShowroomTransform.InverseTransformPosition(Views[DriverViewIndex].Position));
            const FVector ToCard = DriveEventCard ? (DriveEventCard->GetComponentLocation() - DriverEyeWorld) : FVector::ZeroVector;
            const double CardDistCm = ToCard.Size();
            const bool bCrashCardHit = DriveEventCard &&
                TracePanel(DriverEyeWorld, ToCard.GetSafeNormal()).GetComponent() == DriveEventCard;
            bCrashCardVisible = DriveEventCard && DriveEventCard->IsVisible() && ActiveDriveEventCard == EDriveEventCard::Crash &&
                bCrashCardHit && CardDistCm >= 30.0 && CardDistCm <= 44.0;

            RecoverFromTrafficCrash();
            const FCarRoadProjection AfterRecover = Route->Project(Vehicle->GetActorLocation());
            bRecoveredCleanly = !Drive->IsCrashActive() && (!Cabin || (!Cabin->AreHazardLightsOn() && !Cabin->IsAirbagDeployed() && !Cabin->IsWindshieldCracked())) &&
                !Maps->HasDamagedTrafficVisuals() && ActiveDriveEventCard == EDriveEventCard::None &&
                FMath::Abs(AfterRecover.SignedOffset - FCarDriveRoute::PlayerLaneCm) < 25.0;
        }

        // 3. Road end arrival + summary card + route switch
        bool bArrivedAtEnd = false;
        bool bArrivalCardVisible = false;
        bool bArrivalRoutePickerOpened = false;
        if (Maps && Route)
        {
            const FCarRoadSample EndRow = Route->Sample(Route->Length() - 320.0);
            const FVector Forward = EndRow.Tangent.GetSafeNormal2D();
            const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward).GetSafeNormal();
            FVector NearEnd = EndRow.Center + Side * FCarDriveRoute::PlayerLaneCm;
            NearEnd.Z += FCarDriveRoute::BodyHeightCm;
            Vehicle->SetActorTransform(FTransform(FRotationMatrix::MakeFromXZ(-Forward, FVector::UpVector).ToQuat(), NearEnd),
                false, nullptr, ETeleportType::TeleportPhysics);
            SelectDriveGear(ECarDriveGear::Drive);
            const FCarKeyboardDrive Throttle{0.0f, true, false};
            for (int32 Frame = 0; Frame < 180 && !Drive->HasReachedRoadEnd(); ++Frame)
            {
                Drive->Update(1.0f / 30.0f, true, {}, {}, false, &Throttle);
            }
            Drive->RequestPark();
            for (int32 Frame = 0; Frame < 120 && !Drive->IsParked(); ++Frame)
            {
                Drive->Update(1.0f / 30.0f, true, {}, {}, false);
            }
            if (Drive->HasReachedRoadEnd() && Drive->IsParked())
            {
                ShowDriveEventCard(static_cast<uint8>(EDriveEventCard::Arrival));
            }
            bArrivedAtEnd = Drive->HasReachedRoadEnd() && Drive->IsParked();
            bArrivalCardVisible = DriveEventCard && DriveEventCard->IsVisible() && ActiveDriveEventCard == EDriveEventCard::Arrival;
            OpenRouteSwitchFromArrival();
            bArrivalRoutePickerOpened = bDriveMapPanelVisible && ActiveDriveEventCard == EDriveEventCard::None;
        }

        // 4. Xiaomi YU7 driving lock verification
        SelectDriveMap(ECarDriveMap::Showroom);
        SelectComparisonModel(true);
        GoToView(DriverViewIndex);
        UpdateYu7Display();
        const bool bYu7BannerVisible = Yu7DriveDisplay && Yu7DriveDisplay->IsVisible();
        const bool bYu7LockedEasy = !CanStartYu7EasyDrive() && !StartYu7EasyDrive();
        SetYu7Power(true);
        const bool bYu7LockedPowerAndGear = !bYu7Ready && !SelectDriveGear(ECarDriveGear::Drive) && Drive->IsParked();
        SelectComparisonModel(false);

        const bool bAllPassed = bGearSelectorVisible && bGearSelectorHit && bGazeShiftPRND && bDriveModesOk && bPhysicalValidate
            && bOncomingWarned && bCrashTriggered && bCrashHazardOn && bCrashCardVisible && bRecoveredCleanly
            && bArrivedAtEnd && bArrivalCardVisible && bArrivalRoutePickerOpened
            && bYu7BannerVisible && bYu7LockedEasy && bYu7LockedPowerAndGear;
        UE_LOG(LogTemp, Display,
            TEXT("CarSpatial drive-ux-check passed=%d gear_vis=%d gear_hit=%d gaze_prnd=%d modes=%d phys=%d oncoming=%d crash=%d hazard=%d crash_card=%d recover=%d arrived=%d arrival_card=%d route_pick=%d yu7_banner=%d yu7_easy_lock=%d yu7_gear_lock=%d"),
            bAllPassed, bGearSelectorVisible, bGearSelectorHit, bGazeShiftPRND, bDriveModesOk, bPhysicalValidate,
            bOncomingWarned, bCrashTriggered, bCrashHazardOn, bCrashCardVisible, bRecoveredCleanly,
            bArrivedAtEnd, bArrivalCardVisible, bArrivalRoutePickerOpened,
            bYu7BannerVisible, bYu7LockedEasy, bYu7LockedPowerAndGear);
        return;
    }
#if PLATFORM_ANDROID
    if (Args.Num() == 2 && Args[0] == TEXT("horn-mix") && (Args[1] == TEXT("start") || Args[1] == TEXT("save")))
    {
        if (Args[1] == TEXT("start"))
        {
            UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 10.0f);
        }
        else
        {
            UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile,
                TEXT("AudiHorn224"), FString());
        }
        UE_LOG(LogTemp, Display, TEXT("CarSpatial horn mix %s"), *Args[1]);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("ui-audio-mix-check") && HandMenuEntry)
    {
        const FVector Point = HandMenuEntry->GetComponentLocation();
        FHitResult Hit;
        Hit.Component = HandMenuEntry;
        Hit.ImpactPoint = Point;
        UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 2.0f);
        FTimerHandle HoverTimer, ConfirmTimer, SaveTimer;
        auto& Timers = GetWorld()->GetTimerManager();
        Timers.SetTimer(HoverTimer, FTimerDelegate::CreateWeakLambda(this, [this, Hit]
        {
            PlaySpatialFeedback(false, Hit);
        }), 0.42f, false);
        Timers.SetTimer(ConfirmTimer, FTimerDelegate::CreateWeakLambda(this, [this, Hit]
        {
            PlaySpatialFeedback(true, Hit);
        }), 1.1f, false);
        Timers.SetTimer(SaveTimer, FTimerDelegate::CreateWeakLambda(this, [this]
        {
            UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile,
                TEXT("SpatialFeedback223"), FString());
            UE_LOG(LogTemp, Display, TEXT("CarSpatial UI audio mix exported"));
        }), 1.8f, false);
        return;
    }
#endif
    if (Args.Num() == 1 && Args[0] == TEXT("menu-position-check"))
    {
        const bool bWasOpen = bWorldPanelsRequested;
        bWorldPanelsRequested = false;
        RecallPanels();
        UpdateMenuEntry(true);
        const auto* Camera = CastChecked<ACarShowroomVRPawn>(GetOwner())->GetHeadCamera();
        const FVector Eye = Camera->GetComponentLocation();
        const FVector Delta = HandMenuEntry->GetComponentLocation() - Eye;
        const FRotator View = Camera->GetComponentRotation();
        const FRotationMatrix Basis(FRotator(View.Pitch, View.Yaw, 0));
        const FVector Local(FVector::DotProduct(Delta, Basis.GetUnitAxis(EAxis::X)),
            FVector::DotProduct(Delta, Basis.GetUnitAxis(EAxis::Y)), FVector::DotProduct(Delta, Basis.GetUnitAxis(EAxis::Z)));
        const double Azimuth = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));
        const double Elevation = FMath::RadiansToDegrees(FMath::Atan2(Local.Z, FVector2D(Local.X, Local.Y).Size()));
        const FVector Aim = Delta.GetSafeNormal();
        const bool bEntryHit = TracePanel(Eye, Aim).GetComponent() == HandMenuEntry;
        ConfirmPointer(Pointer, Eye, Aim);
        const bool bOpen = bWorldPanelsRequested && Panels[3]->IsVisible();
        const bool bSharedWindowOpen = Panels[4]->IsVisible();
        ConfirmPointer(Pointer, Eye, Aim);
        const bool bClose = !bWorldPanelsRequested && !Panels[3]->IsVisible();
        bWorldPanelsRequested = bWasOpen;
        RecallPanels();
        UE_LOG(LogTemp, Display, TEXT("CarSpatial menu position seated=%d right_deg=%.1f up_deg=%.1f hit=%d open=%d close=%d shared=%d"),
            OutsideSeat.IsSet(), Azimuth, Elevation, bEntryHit, bOpen, bClose, bSharedWindowOpen);
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("easy-ui-check") && CanStartYu7EasyDrive() && Yu7DriveDisplay)
    {
        const FVector2D DrawSize = Yu7DriveDisplay->GetDrawSize();
        const FVector Target = Yu7DriveDisplay->GetComponentTransform().TransformPosition(FVector(0, 92 * MenuRasterScale - DrawSize.X * 0.5, 0));
        const FVector Normal = Yu7DriveDisplay->GetForwardVector();
        const FVector RayStart = Target + Normal * 45.0;
        const bool bHit = TracePanel(RayStart, -Normal).GetComponent() == Yu7DriveDisplay;
        ConfirmPointer(Pointer, RayStart, -Normal);
        const bool bStarted = Drive->IsEasyDriving() && bYu7Ready;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial YU7 easy button hit=%d started=%d"), bHit, bStarted);
        if (bStarted)
        {
            Drive->RequestPark();
            Drive->Update(1.0f / 60.0f, IsEngineOn(), {}, {}, false);
            Drive->ReturnToShowroom(GetOwner());
            SetYu7Power(false);
        }
        return;
    }
    if (Args.Num() == 1 && Args[0] == TEXT("vehicle-repair-state") && Vehicle)
    {
        const FTransform CarTransform = Vehicle->GetActorTransform();
        for (const USceneComponent* Part : TInlineComponentArray<USceneComponent*>(Vehicle))
        {
            const FName Name = Part->GetFName();
            if (Name == TEXT("trunk") || Name == TEXT("L_frontdoor") || Name == TEXT("R_frontdoor"))
            {
                const FRotator Relative = Part->GetComponentTransform().GetRelativeTransform(CarTransform).Rotator();
                UE_LOG(LogTemp, Display, TEXT("CarSpatial repair part=%s rotation=%s"), *Name.ToString(), *Relative.ToString());
            }
            if (Name == TEXT("SM_hood") || Name == TEXT("SM_doorPanelLeft") || Name == TEXT("SM_doorMainRight") ||
                Name == TEXT("SM_trunkMain"))
            {
                const UMeshComponent* Mesh = Cast<UMeshComponent>(Part);
                UE_LOG(LogTemp, Display, TEXT("CarSpatial repair part=%s paint=%s"), *Name.ToString(),
                    *GetNameSafe(Mesh ? Mesh->GetMaterial(0) : nullptr));
            }
        }
    }
    else if ((Args.Num() == 1 || (Args.Num() == 2 && Args[1] == TEXT("lcd"))) && Args[0] == TEXT("drive-check") && Drive)
    {
        GoToView(DriverViewIndex);
        if (Drive->IsElectric())
        {
            SetYu7Power(true);
            const bool bMenuShift = SelectDriveGear(ECarDriveGear::Drive) && Drive->GetInstrumentGear().EqualTo(INVTEXT("D"))
                && SelectDriveGear(ECarDriveGear::Reverse) && Drive->GetInstrumentGear().EqualTo(INVTEXT("R"))
                && SelectDriveGear(ECarDriveGear::Park) && Drive->IsParked();
            Drive->ReturnToShowroom(GetOwner());
            UE_LOG(LogTemp, Display, TEXT("CarSpatial YU7 menu shifts=%d"), bMenuShift);
            TArray<FString> InstrumentGears;
            TArray<int32> Speeds;
            const bool bDrivePassed = Drive->Validate(IsEngineOn(), [this, &InstrumentGears, &Speeds]
            {
                InstrumentGears.Add(Drive->GetInstrumentGear().ToString());
                Speeds.Add(Drive->GetSpeedKph());
            });
            const bool bDisplayPassed = InstrumentGears == TArray<FString>{TEXT("P"), TEXT("D"), TEXT("D"), TEXT("R"), TEXT("P")}
                && Speeds.Num() == 5 && Speeds[0] == 0 && Speeds[1] > 0 && Speeds[2] == 0 && Speeds[3] > 0 && Speeds[4] == 0;
            SetYu7Power(false);
            UE_LOG(LogTemp, Display, TEXT("CarSpatial YU7 drive check passed=%d display=%d power_off=%d"),
                bDrivePassed, bDisplayPassed, !IsEngineOn());
            if (StartYu7EasyDrive())
            {
                UE_LOG(LogTemp, Display, TEXT("CarSpatial YU7 easy validation passed=%d"), Drive->ValidateEasyDrive());
                SetYu7Power(false);
            }
            return;
        }
        if (!IsEngineOn())
        {
            RunVehicleAction(IgnitionActionIndex);
        }
        TArray<FVector2D> Angles;
        TArray<float> Rpm;
        TArray<FString> Gears;
        if (Cabin)
        {
            Cabin->SetInstrumentsVisible(true, IsEngineOn());
        }
        const bool bCaptureInstrument = Args.Num() == 2;
        Drive->Validate(IsEngineOn(), [this, &Angles, &Rpm, &Gears, bCaptureInstrument]
        {
            if (Cabin)
            {
                Cabin->Update(0.0f, IsEngineOn());
                Angles.Add(Cabin->GetNeedleAngles());
                Rpm.Add(Drive->GetEngineRPM());
                Gears.Add(Drive->GetInstrumentGear().ToString());
                if (bCaptureInstrument)
                {
                    Cabin->CaptureInstrumentForValidation(Angles.Num() - 1);
                }
            }
        });
        if (Angles.Num() == 5)
        {
            const bool bIdle = Angles[0].X < 0.1 && Angles[0].Y > 25.0 && Gears[0] == TEXT("P");
            const bool bAccelerating = Angles[1].X > 18.0 && Angles[1].Y > Angles[0].Y + 20.0 && Gears[1] == TEXT("D2");
            const bool bBraked = Angles[2].X < 0.1 && Angles[2].Y < Angles[1].Y && Gears[2] == TEXT("D1");
            const bool bReverse = Angles[3].X > 4.0 && Gears[3] == TEXT("R");
            const bool bParked = Gears[4] == TEXT("P") && Angles[4].X < 0.1;
            UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit instruments idle=%d accel=%d braked=%d reverse=%d parked=%d idle_rpm=%.0f drive_rpm=%.0f speed_needle_deg=%.1f gear=%s"),
                bIdle, bAccelerating, bBraked, bReverse, bParked, Rpm[0], Rpm[1], Angles[1].X, *Gears[1]);
        }
        RunVehicleAction(IgnitionActionIndex);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial drive check shutdown=%d"), !IsEngineOn());
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("cockpit-check") && Cabin)
    {
        GoToView(DriverViewIndex);
        const auto Door = [this](FName Name) -> USceneComponent*
        {
            TInlineComponentArray<USceneComponent*> Parts(Vehicle);
            for (auto* Part : Parts)
            {
                if (Part->GetFName() == Name)
                {
                    return Part;
                }
            }
            return nullptr;
        };
        USceneComponent* Left = Door(TEXT("L_frontdoor"));
        USceneComponent* Right = Door(TEXT("R_frontdoor"));
        const FQuat LeftClosed = Left ? Left->GetComponentQuat() : FQuat::Identity;
        const FQuat RightClosed = Right ? Right->GetComponentQuat() : FQuat::Identity;
        Cabin->CheckControls([this](ECarCabinControl Control, bool bLower) { ActivateCabinControl(Control, bLower); });
        FTimerHandle OpenTimer;
        GetWorld()->GetTimerManager().SetTimer(OpenTimer, FTimerDelegate::CreateWeakLambda(this, [this, Left, Right, LeftClosed, RightClosed]
        {
            const bool bLeftOpened = IsValid(Left) && Left->GetComponentQuat().AngularDistance(LeftClosed) > 0.2;
            const bool bRightOpened = IsValid(Right) && Right->GetComponentQuat().AngularDistance(RightClosed) > 0.2;
            UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit door motion left_open=%d right_open=%d"), bLeftOpened, bRightOpened);
            RunVehicleAction(0);
            RunVehicleAction(1);
            FTimerHandle CloseTimer;
            GetWorld()->GetTimerManager().SetTimer(CloseTimer, FTimerDelegate::CreateWeakLambda(this, [Left, Right, LeftClosed, RightClosed]
            {
                const bool bLeftClosed = IsValid(Left) && Left->GetComponentQuat().AngularDistance(LeftClosed) < 0.16;
                const bool bRightClosed = IsValid(Right) && Right->GetComponentQuat().AngularDistance(RightClosed) < 0.16;
                UE_LOG(LogTemp, Display, TEXT("CarSpatial cockpit door motion left_closed=%d right_closed=%d"), bLeftClosed, bRightClosed);
            }), 3.6f, false);
        }), 3.6f, false);
    }
    else if (Args.Num() == 1 && (Args[0] == TEXT("perf-drive") || Args[0] == TEXT("perf-drive-long") ||
        Args[0] == TEXT("perf-drive-fast")) && Drive)
    {
        if (Drive->IsElectric())
        {
            SetYu7Power(true);
        }
        if (bDriverSeated && Drive->IsParked() && IsEngineOn() && !bMixedReality &&
            Drive->Shift(ECarDriveGear::Drive, true, Drive->IsElectric()))
        {
            const FCarDriveRoute* RoadRoute = GetWorld()->GetSubsystem<UCarDriveMap>()->GetRoute();
            BenchmarkRoute = RoadRoute ? RoadRoute->Centerline(FCarDriveRoute::PlayerLaneCm) : UCarVRDrive::GetRouteCenterline(ShowroomTransform);
            bBenchmarkRightHandOnly = false;
            bFastRoadValidation = Args[0] == TEXT("perf-drive-fast") && RoadRoute;
            if (bFastRoadValidation)
            {
                GetWorld()->GetWorldSettings()->SetTimeDilation(2.8f);
            }
            BenchmarkEndTime = GetWorld()->GetRealTimeSeconds() + (Args[0] == TEXT("perf-drive") ? 45.0 : 520.0);
            UE_LOG(LogTemp, Display, TEXT("CarSpatial benchmark drive started"));
        }
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("perf-drive-free-left") && !BenchmarkRoute.IsEmpty() && Drive && !Drive->IsElectric())
    {
        bBenchmarkRightHandOnly = true;
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("perf-overlaps") && Vehicle)
    {
        const USceneComponent* Root = Vehicle->GetRootComponent();
        if (Root)
        {
            UE_LOG(LogTemp, Display, TEXT("CarSpatial benchmark car overlap cache can_skip=%d"), Root->ShouldSkipUpdateOverlaps());
        }
        for (UPrimitiveComponent* Part : TInlineComponentArray<UPrimitiveComponent*>(Vehicle))
        {
            if (Part->GetGenerateOverlapEvents() && Part->IsQueryCollisionEnabled())
            {
                UE_LOG(LogTemp, Display, TEXT("CarSpatial benchmark active overlap component=%s"), *Part->GetName());
            }
        }
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("perf-meshes"))
    {
        for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        {
            for (UStaticMeshComponent* Part : TInlineComponentArray<UStaticMeshComponent*>(*It))
            {
                UStaticMesh* Mesh = Part->GetStaticMesh();
                const FStaticMeshRenderData* Data = Mesh ? Mesh->GetRenderData() : nullptr;
                if (Data && Data->LODResources.Num() && Part->IsVisible())
                {
                    const int32 Lod = FMath::Clamp(FMath::Max(Part->ForcedLodModel - 1, Mesh->GetMinLODIdx()),
                        0, Data->LODResources.Num() - 1);
                    const auto& Resource = Data->LODResources[Lod];
                    UE_LOG(LogTemp, Display, TEXT("CarSpatial benchmark mesh actor=%s part=%s mesh=%s lod=%d tris=%d sections=%d shadow=%d"),
                        *It->GetName(), *Part->GetName(), *Mesh->GetName(), Lod, Resource.GetNumTriangles(),
                        Resource.Sections.Num(), Part->CastShadow);
                }
            }
        }
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("perf-horizon") &&
        (Args[1] == TEXT("source") || Args[1] == TEXT("batch")))
    {
        const bool bBatched = Args[1] == TEXT("batch");
        SetMobileHorizonBatched(bBatched);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial benchmark horizon batched=%d"), bBatched);
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("drive-preview") && Drive)
    {
        GoToView(DriverViewIndex);
        if (!IsEngineOn())
        {
            RunVehicleAction(IgnitionActionIndex);
        }
        SelectDriveGear(ECarDriveGear::Drive);
    }
    else if (Args.Num() == 3 && Args[0] == TEXT("select"))
    {
        Select(FCString::Atoi(*Args[1]), FCString::Atoi(*Args[2]));
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("restore"))
    {
        RestorePreset(FCString::Atoi(*Args[1]));
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("save"))
    {
        SavePreset();
    }
    else if (Args.Num() == 1 && (Args[0] == TEXT("mr") || Args[0] == TEXT("vr")))
    {
        SetMixedReality(Args[0] == TEXT("mr"));
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("confirm"))
    {
        Confirm();
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("recall"))
    {
        RecallPanelMenu();
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("floating-menu"))
    {
        ToggleWorldPanels();
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("cabin-check"))
    {
        FTimerHandle TestTimer;
        GetWorld()->GetTimerManager().SetTimer(TestTimer, this, &UCarSpatialConfigurator::CheckCabinControls, 1.25f, false);
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("cabin-wrist-check") && Vehicle && WristMenu)
    {
        CheckCabinWrist();
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("wrist-check"))
    {
        bWristTestBoth = Args[1] == TEXT("both");
        bWristTestConfig = Args[1] == TEXT("config");
        bWristTestScene = Args[1] == TEXT("scene");
        CheckWristMenu(Args[1] == TEXT("right"));
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("wrist-preview"))
    {
        CloseWristMenu();
        WristTestSeconds = -1.0f;
        bWristPreview = Args[1] == TEXT("left") || Args[1] == TEXT("right");
        bWristTestRight = Args[1] == TEXT("right");
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("wrist-preview-config"))
    {
        CloseWristMenu();
        WristTestSeconds = -1.0f;
        bWristPreview = true;
        bWristTestRight = false;
        ShowWristPage(WristVariants, 0);
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("back"))
    {
        Back();
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("menu"))
    {
        ToggleVehiclePanel();
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("render") &&
        (Args[1] == TEXT("performance") || Args[1] == TEXT("detail")))
    {
        SetFrameRatePriority(Args[1] == TEXT("performance"));
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("photo"))
    {
        TakePhoto();
    }
#if !UE_BUILD_SHIPPING
    else if (Args.Num() == 1 && Args[0] == TEXT("render-profile-state"))
    {
        const auto Read = [](const TCHAR* Name)
        {
            const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
            return Variable ? Variable->GetFloat() : -1.0f;
        };
        UE_LOG(LogTemp, Display, TEXT("CarSpatial render state detail=%d seated=%d driving=%d scale=%.0f shadow=%.0f sharpen=%.0f"),
            !bFrameRatePriority, OutsideSeat.IsSet(), bReduceMovingCabinGeometry,
            Read(TEXT("xr.SecondaryScreenPercentage.HMDRenderTarget")), Read(TEXT("r.ShadowQuality")),
            Read(TEXT("r.Mobile.PICO.SharpeningSetting")));
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("shadow-state") && Weather.IsValid())
    {
        Weather->LogShadowState();
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("comparison-headlights") && Cabin)
    {
        Cabin->ToggleHeadlights();
    }
    else if ((Args.Num() == 2 || (Args.Num() == 3 && Args[2].IsNumeric())) &&
        Args[0] == TEXT("comparison-camera") &&
        (Args[1] == TEXT("driver") || Args[1] == TEXT("exterior")))
    {
        const bool bDriver = Args[1] == TEXT("driver");
        const double Pitch = Args.Num() == 3 ? FMath::Clamp(FCString::Atod(*Args[2]), -30.0, 30.0) : 0.0;
        FTimerHandle AlignTimer;
        GetWorld()->GetTimerManager().SetTimer(AlignTimer, FTimerDelegate::CreateWeakLambda(this, [this, bDriver, Pitch]
        {
            ACarShowroomVRPawn* Pawn = Cast<ACarShowroomVRPawn>(GetOwner());
            if (!Pawn || !Vehicle || bMixedReality || bDriver != bDriverSeated)
            {
                return;
            }
            FVector Target = Views[bDriver ? DriverViewIndex : 0].Position;
            if (!bDriver)
            {
                Target.Z = 165.0f;
            }
            const FVector Heading = bDriver ? -Vehicle->GetActorForwardVector() : Vehicle->GetActorLocation() - Target;
            const FQuat Rotation = FRotator(Pitch, Heading.Rotation().Yaw, 0.0).Quaternion();
            const UCameraComponent* Camera = Pawn->GetHeadCamera();
            Pawn->SetActorRotation(Rotation * Camera->GetComponentQuat().Inverse() * Pawn->GetActorQuat());
            Pawn->AddActorWorldOffset(Target - Camera->GetComponentLocation());
            UE_LOG(LogTemp, Display, TEXT("CarSpatial comparison camera %s position=%s rotation=%s"),
                bDriver ? TEXT("driver") : TEXT("exterior"),
                *Camera->GetComponentLocation().ToString(), *Camera->GetComponentRotation().ToString());
        }), 1.25f, false);
    }
#endif
    else if (Args.Num() == 3 && Args[0] == TEXT("comparison-sun") && Args[1].IsNumeric() && Args[2].IsNumeric())
    {
        const FRotator Rotation(FCString::Atod(*Args[1]), FCString::Atod(*Args[2]), 0.0);
        if (!Weather.IsValid() || !Weather->SetComparisonSunRotation(Rotation))
        {
            UE_LOG(LogTemp, Warning, TEXT("CarSpatial comparison sun requires a movable showroom sun"));
        }
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("comparison-ui") &&
        (Args[1] == TEXT("hide") || Args[1] == TEXT("show")))
    {
        const bool bHide = Args[1] == TEXT("hide");
        TInlineComponentArray<UWidgetComponent*> Overlays(GetOwner());
        for (UWidgetComponent* Overlay : Overlays)
        {
            if (Overlay->GetFName() != TEXT("InstrumentLCD"))
            {
                Overlay->SetHiddenInGame(bHide);
            }
        }
        if (IgnitionLeader)
        {
            IgnitionLeader->SetHiddenInGame(bHide);
        }
        if (ControllerRay)
        {
            ControllerRay->SetHiddenInGame(bHide);
        }
        UE_LOG(LogTemp, Display, TEXT("CarSpatial comparison overlays hidden=%d count=%d"), bHide, Overlays.Num());
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("audio"))
    {
        ToggleAudio();
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("controller"))
    {
        CastChecked<ACarShowroomVRPawn>(GetOwner())->LogControllerState();
    }
    else if (Args.Num() == 1 && Args[0] == TEXT("controller-interaction-check"))
    {
        CastChecked<ACarShowroomVRPawn>(GetOwner())->CheckControllerInteraction();
    }
#if PLATFORM_ANDROID
    else if (Args.Num() == 1 && Args[0] == TEXT("controller-model-photo"))
    {
        CastChecked<ACarShowroomVRPawn>(GetOwner())->CaptureControllerModels();
    }
#endif
    else if (Args.Num() == 1 && Args[0] == TEXT("weather-panel"))
    {
        ToggleWeatherPanel();
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("weather") && Args[1].IsNumeric())
    {
        SelectWeather(FCString::Atoi(*Args[1]));
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("vehicle"))
    {
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(VehicleActions); ++Index)
        {
            if (Args[1] == VehicleActions[Index].Id)
            {
                RunVehicleAction(Index);
                break;
            }
        }
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("view"))
    {
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Views); ++Index)
        {
            if (Args[1] == Views[Index].Id)
            {
                GoToView(Index);
                break;
            }
        }
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("move"))
    {
        auto* Pawn = CastChecked<ACarShowroomVRPawn>(GetOwner());
        const FVector Before = Pawn->GetActorLocation();
        Pawn->MoveInView(FVector2D(0, 1), FMath::Clamp(FCString::Atod(*Args[1]), -50., 50.));
        UE_LOG(LogTemp, Display, TEXT("CarSpatial dev move %s -> %s"), *Before.ToString(), *Pawn->GetActorLocation().ToString());
    }
    else if (Args.Num() == 2 && Args[0] == TEXT("turn"))
    {
        CastChecked<ACarShowroomVRPawn>(GetOwner())->SnapTurn(FCString::Atod(*Args[1]));
    }
#endif
}

#undef LOCTEXT_NAMESPACE
