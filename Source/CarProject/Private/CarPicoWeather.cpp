#include "CarPicoWeather.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWave.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialParameterCollection.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "UObject/UnrealType.h"

namespace
{
constexpr float TransitionDuration = 2.0f;
constexpr int32 ParticleCount = 896;
constexpr float PrecipitationRadius = 520.0f;
constexpr float LightningDuration = 0.42f;
// The authored car pivot is 117 cm in front of the midpoint of its axles.
constexpr double AxleMidpointLocalX = 117.0;
// Sun direction measured in the Windows showroom at 08:00.
const FRotator MorningSun(-25.658906, -73.897886, 0.0);
const FName ShadowProjectionParameter(TEXT("Sun Projection"));
const FName ShadowDirectionalityParameter(TEXT("Sun Directionality"));

float ReadPresetValue(const UObject& Preset, const FName PropertyName)
{
    const FNumericProperty* Field = FindFProperty<FNumericProperty>(Preset.GetClass(), PropertyName);
    return Field && Field->IsFloatingPoint()
        ? static_cast<float>(Field->GetFloatingPointPropertyValue(Field->ContainerPtrToValuePtr<void>(&Preset)))
        : 0.0f;
}

float ReadIntensity(const UObject& Preset, const FName PropertyName)
{
    return FMath::Clamp(ReadPresetValue(Preset, PropertyName) * 0.1f, 0.0f, 1.0f);
}
}

ACarPicoWeather::ACarPicoWeather()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = 1.0f / 30.0f;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("WeatherRoot")));

    ThunderAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("Thunder"));
    ThunderAudio->SetupAttachment(RootComponent);
    ThunderAudio->bAutoActivate = false;
    ThunderAudio->bAllowSpatialization = false;
    ThunderAudio->SetVolumeMultiplier(.65f);
    LightningBolt = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LightningBolt"));
    LightningBolt->SetupAttachment(RootComponent);
    LightningBolt->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LightningBolt->SetCanEverAffectNavigation(false);
    LightningBolt->SetCastShadow(false);
    LightningBolt->SetVisibility(false);
    Precipitation = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Precipitation"));
    SnowPrecipitation = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SnowPrecipitation"));
    for (UInstancedStaticMeshComponent* Layer : {Precipitation.Get(), SnowPrecipitation.Get()})
    {
        Layer->SetupAttachment(RootComponent);
        Layer->SetMobility(EComponentMobility::Movable);
        Layer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Layer->SetCanEverAffectNavigation(false);
        Layer->SetCastShadow(false);
        Layer->SetVisibility(false);
        Layer->SetBoundsScale(3.0f);
    }
}

void ACarPicoWeather::BeginPlay()
{
    Super::BeginPlay();
    ThunderSound = LoadObject<USoundWave>(nullptr, TEXT("/Game/UltraDynamicSky/Sound/Close_Thunder/CloseThunder_1.CloseThunder_1"));
    ThunderAudio->SetSound(ThunderSound);
    LightningBolt->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    LightningBolt->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/CarConfigurator/VRWeather/M_StormLightning.M_StormLightning")));
    // Coordinates in the vertical plane of the strike, in centimetres.
    const auto Segment = [this](FVector FromPoint, FVector ToPoint, double Width)
    {
        const FVector Delta = ToPoint - FromPoint;
        LightningBolt->AddInstance(FTransform(Delta.Rotation(), (ToPoint + FromPoint) * .5,
            FVector(Delta.Size() / 100., Width / 100., Width / 100.)));
    };
    const FVector Top(0, -950, 7600), Bend(0, 130, 5050), Elbow(0, -440, 5120), Fork(0, 280, 3250);
    Segment(Top, Bend, 95); Segment(Bend, Elbow, 75); Segment(Elbow, Fork, 80);
    Segment(Fork, FVector(0, -520, 780), 65);
    Segment(Fork, FVector(0, 1300, 2460), 44);
    Segment(FVector(0, 1300, 2460), FVector(0, 1550, 1500), 32);
    if (auto* Motion = LoadObject<UMaterialParameterCollection>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/MPC_WindshieldMotion.MPC_WindshieldMotion")))
    {
        WindshieldParameters = GetWorld()->GetParameterCollectionInstance(Motion);
    }
    if (WeatherParameters)
    {
        Parameters = GetWorld()->GetParameterCollectionInstance(WeatherParameters);
        if (Parameters)
        {
            Parameters->SetVectorParameterValue(TEXT("Lightning Color"), FLinearColor::Black);
        }
    }
    if (ParticleMesh && ParticleMaterial)
    {
        BuildPrecipitation(*Precipitation, true);
        BuildPrecipitation(*SnowPrecipitation, false);
    }

    if (SelectPreset(0))
    {
        Current = Target;
        TransitionTime = TransitionDuration;
        ApplyWeather();
    }
    else
    {
        UE_LOG(LogTemp, Error, TEXT("PicoWeather failed to initialize: %d presets, parameter collection=%d"),
            Presets.Num(), IsValid(Parameters));
        SetActorTickEnabled(false);
    }
}

FText ACarPicoWeather::GetPresetLabel(int32 Index) const
{
    if (!Presets.IsValidIndex(Index) || !Presets[Index])
    {
        return FText::GetEmpty();
    }
    static const TMap<FName, FText> Labels = {
        {TEXT("Clear_Skies"), NSLOCTEXT("CarConfigurator", "ClearSkies", "晴朗")},
        {TEXT("Partly_Cloudy"), NSLOCTEXT("CarConfigurator", "PartlyCloudy", "多云")},
        {TEXT("Cloudy"), NSLOCTEXT("CarConfigurator", "Cloudy", "厚云")},
        {TEXT("Overcast"), NSLOCTEXT("CarConfigurator", "Overcast", "阴天")},
        {TEXT("Foggy"), NSLOCTEXT("CarConfigurator", "Foggy", "雾天")},
        {TEXT("Rain_Light"), NSLOCTEXT("CarConfigurator", "LightRain", "小雨")},
        {TEXT("Rain"), NSLOCTEXT("CarConfigurator", "Rain", "雨天")},
        {TEXT("Rain_Thunderstorm"), NSLOCTEXT("CarConfigurator", "雷暴", "雷阵雨")},
        {TEXT("Snow_Light"), NSLOCTEXT("CarConfigurator", "LightSnow", "小雪")},
        {TEXT("Snow"), NSLOCTEXT("CarConfigurator", "Snow", "雪天")},
        {TEXT("Snow_Blizzard"), NSLOCTEXT("CarConfigurator", "暴雪", "暴雪")},
        {TEXT("Sand_Dust_Calm"), NSLOCTEXT("CarConfigurator", "DustHaze", "浮尘")},
        {TEXT("Sand_Dust_Storm"), NSLOCTEXT("CarConfigurator", "DustStorm", "沙尘暴")},
    };
    const FText* Label = Labels.Find(Presets[Index]->GetFName());
    return Label ? *Label : NSLOCTEXT("CarConfigurator", "OtherWeather", "其他天气");
}

bool ACarPicoWeather::SelectPreset(int32 Index)
{
    if (!Presets.IsValidIndex(Index) || !Presets[Index] || !Parameters)
    {
        return false;
    }
    const UObject& Preset = *Presets[Index];
    From = Current;
    Target.Air = FVector4f(ReadIntensity(Preset, TEXT("Cloud Coverage")), ReadIntensity(Preset, TEXT("Rain")),
        ReadIntensity(Preset, TEXT("Snow")), ReadIntensity(Preset, TEXT("Fog")));
    Target.Surface = FVector4f(ReadPresetValue(Preset, TEXT("Material Wetness")),
        ReadPresetValue(Preset, TEXT("Material Snow Coverage")), ReadPresetValue(Preset, TEXT("Material Dust Coverage")),
        ReadIntensity(Preset, TEXT("Dust")));
    bThunderstorm = Preset.GetFName() == TEXT("Rain_Thunderstorm");
    ThunderAt = -1.;
    if (!bThunderstorm) { ThunderAudio->Stop(); }
    NextLightningTime = GetWorld()->GetTimeSeconds() + 4.0;
    TransitionTime = 0.0f;
    SelectedIndex = Index;
    SetActorTickEnabled(true);
    UE_LOG(LogTemp, Display, TEXT("PicoWeather select %s rain=%.2f snow=%.2f wet=%.2f cover=%.2f"),
        *Preset.GetName(), Target.Air.Y, Target.Air.Z, Target.Surface.X, Target.Surface.Y);
    return true;
}

void ACarPicoWeather::SetShowroomVisible(bool bVisible)
{
    bShowroomVisible = bVisible;
    UpdateLightning();
    ApplyWeather();
    UpdatePrecipitation();
    SetActorTickEnabled(true);
}

void ACarPicoWeather::SetShadowVehicle(AActor* Vehicle)
{
    if (bHidParkedWipers && ParkedWipers.IsValid()) { ParkedWipers->SetHiddenInGame(false); }
    bHidParkedWipers = false;
    ParkedWipers.Reset();
    if (Vehicle)
    {
        for (auto* Part : TInlineComponentArray<UStaticMeshComponent*>(Vehicle))
        {
            if (Part->GetStaticMesh() && Part->GetStaticMesh()->GetFName() == TEXT("SM_Windshieldwipers"))
            {
                ParkedWipers = Part;
                break;
            }
        }
    }
#if PLATFORM_ANDROID
    if (!Vehicle || !Vehicle->GetRootComponent() || !ParticleMesh)
    {
        return;
    }
    if (SoftShadow)
    {
        SoftShadow->AttachToComponent(Vehicle->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
        return;
    }
    UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/M_PicoWeatherContactShadow.M_PicoWeatherContactShadow"));
    if (!Material)
    {
        return;
    }
    // Both showroom models share this footprint; keep its visibility independent of the factory actor.
    SoftShadow = NewObject<UStaticMeshComponent>(this, TEXT("OvercastContactShadow"));
    SoftShadow->SetupAttachment(Vehicle->GetRootComponent());
    SoftShadow->SetMobility(EComponentMobility::Movable);
    SoftShadow->SetRelativeLocation(FVector(AxleMidpointLocalX, 0.0, -24.5));
    SoftShadow->SetRelativeScale3D(FVector(10.8, 7.5, 1.0));
    SoftShadow->SetStaticMesh(ParticleMesh);
    SoftShadow->CreateDynamicMaterialInstance(0, Material);
    SoftShadow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SoftShadow->SetGenerateOverlapEvents(false);
    SoftShadow->SetCanEverAffectNavigation(false);
    SoftShadow->SetCastShadow(false);
    SoftShadow->SetVisibility(false);
    SoftShadow->RegisterComponent();
    ApplyWeather();
#endif
}

void ACarPicoWeather::SetMobileShadowProfile(bool bDynamicSun, bool bProjectOnGround)
{
    if (bUseDynamicMobileSun != bDynamicSun || bProjectMobileShadow != bProjectOnGround)
    {
        bUseDynamicMobileSun = bDynamicSun;
        bProjectMobileShadow = bProjectOnGround;
        ApplyWeather();
    }
}

#if !UE_BUILD_SHIPPING
void ACarPicoWeather::LogShadowState() const
{
    const UDirectionalLightComponent* Light = Sun.Get();
    UE_LOG(LogTemp, Display, TEXT("PicoWeather shadow state preset=%d dynamic=%d projected=%d sun=%s"),
        SelectedIndex, Light && Light->CastShadows, SoftShadow && SoftShadow->IsVisible(),
        Light ? *Light->GetComponentRotation().ToString() : TEXT("none"));
}

bool ACarPicoWeather::SetComparisonSunRotation(const FRotator& Rotation)
{
    UDirectionalLightComponent* Light = Sun.Get();
    if (!Light || Light->Mobility != EComponentMobility::Movable)
    {
        return false;
    }

    Light->SetWorldRotation(Rotation);
    ApplyWeather();
    UE_LOG(LogTemp, Display, TEXT("PicoWeather comparison sun %s"), *Light->GetComponentRotation().ToString());
    return true;
}
#endif

void ACarPicoWeather::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    // Lighting lives in an always-loaded streaming level and can arrive after BeginPlay.
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now >= NextLightingSearchTime && (!Sun.IsValid() || !Skylight.IsValid() || !Fog.IsValid()))
    {
        NextLightingSearchTime = Now + 0.5;
        for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
        {
            if (!Sun.IsValid())
            {
                Sun = Cast<UDirectionalLightComponent>(It->GetLightComponent());
                bShowroomSunCastsShadows = Sun.IsValid() && Sun->CastShadows;
                if (UDirectionalLightComponent* Light = Sun.Get(); Light && Light->Mobility == EComponentMobility::Movable)
                {
                    Light->SetWorldRotation(MorningSun);
                    Light->SetSpecularScale(0.55f);
#if PLATFORM_ANDROID
                    // Limit the single mobile cascade to the car and its immediate surroundings.
                    Light->SetDynamicShadowDistanceMovableLight(1300.0f);
#endif
                    UE_LOG(LogTemp, Display, TEXT("PicoWeather morning sun %s"), *Light->GetComponentRotation().ToString());
                }
            }
            break;
        }
        for (TActorIterator<ASkyLight> It(GetWorld()); !Skylight.IsValid() && It; ++It)
        {
            Skylight = It->GetLightComponent();
            break;
        }
        for (TActorIterator<AExponentialHeightFog> It(GetWorld()); !Fog.IsValid() && It; ++It)
        {
            Fog = It->GetComponent();
            if (UExponentialHeightFogComponent* HeightFog = Fog.Get())
            {
                HeightFog->SetStartDistance(200.0f);
                HeightFog->SetFogHeightFalloff(0.08f);
                HeightFog->SetFogMaxOpacity(0.98f);
            }
            bFogInitialized = false;
            break;
        }
        ApplyWeather();
    }
    if (TransitionTime < TransitionDuration)
    {
        TransitionTime = FMath::Min(TransitionTime + DeltaSeconds, TransitionDuration);
        const float Alpha = FMath::SmoothStep(0.0f, 1.0f, TransitionTime / TransitionDuration);
        Current.Air = FMath::Lerp(From.Air, Target.Air, Alpha);
        Current.Surface = FMath::Lerp(From.Surface, Target.Surface, Alpha);
        ApplyWeather();
        if (TransitionTime >= TransitionDuration)
        {
            UE_LOG(LogTemp, Display, TEXT("PicoWeather settled option=%d wet=%.2f cover=%.2f fog=%.3f density=%.3f particles=%d"),
                SelectedIndex, Current.Surface.X, Current.Surface.Y, Current.Air.W, AppliedFogDensity,
                FMath::Max(Current.Air.Y, Current.Air.Z) > 0.02f ? ParticleCount : 0);
        }
    }
    UpdateWindshield(DeltaSeconds);
    UpdatePrecipitation();
    UpdateLightning();
    if (TransitionTime >= TransitionDuration && !bThunderstorm && !Precipitation->IsVisible() && !SnowPrecipitation->IsVisible() &&
        SweepPhase < 0.0f && GlassSnow <= 0.0f && Sun.IsValid() && Skylight.IsValid() && Fog.IsValid())
    {
        SetActorTickEnabled(false);
    }
}

void ACarPicoWeather::UpdateWindshield(float DeltaSeconds)
{
    if (!WindshieldParameters) { return; }
    const bool bExposed = bShowroomVisible && !bTunnelSheltered;
    const float Rain = bExposed ? Current.Air.Y : 0.0f;
    const float Snow = bExposed ? Current.Air.Z : 0.0f;
    constexpr float ParkedSeconds = 4.5f;
    const bool bRequested = FMath::Max(Rain, Snow) > 0.025f;
    GlassSnow = FMath::Clamp(GlassSnow + DeltaSeconds *
        (Snow > 0.01f ? Snow * 0.065f : -(0.055f + Rain * 0.14f)), 0.0f, 1.0f);
    if (SweepPhase >= 0.0f) { SweepPhase += DeltaSeconds / StrokeSeconds; }
    // Phase 0..1 covers the outward and return strokes. The remaining interval is a parked dwell.
    FirstSweepWait = bRequested && SweepPhase < 0.0f ? FirstSweepWait + DeltaSeconds : 0.0f;
    if (bRequested && (SweepPhase < 0.0f ? FirstSweepWait >= ParkedSeconds : (SweepPhase - 1.0f) * StrokeSeconds >= ParkedSeconds))
    {
        const float OldCycleSeconds = SweepPhase < 0.0f ? 1000.0f : SweepPhase * StrokeSeconds;
        PreviousCycle = OldCycleSeconds / StrokeSeconds;
        SweepPhase = 0.0f;
    }
    else if (!bRequested && SweepPhase >= 1.0f)
    {
        SweepPhase = -1.0f;
    }
    if (auto* Rest = ParkedWipers.Get())
    {
        if (SweepPhase >= 0.0f && !Rest->bHiddenInGame)
        {
            Rest->SetHiddenInGame(true);
            bHidParkedWipers = true;
        }
        else if (SweepPhase < 0.0f && bHidParkedWipers)
        {
            Rest->SetHiddenInGame(false);
            bHidParkedWipers = false;
        }
    }
    WindshieldParameters->SetVectorParameterValue(TEXT("Sweep"), FLinearColor(SweepPhase, StrokeSeconds, PreviousCycle, FirstSweepWait));
    WindshieldParameters->SetVectorParameterValue(TEXT("GlassWeather"), FLinearColor(Rain, Snow, GlassSnow, 0));
}

#if !UE_BUILD_SHIPPING
void ACarPicoWeather::LogWindshieldState() const
{
    UE_LOG(LogTemp, Display, TEXT("Windshield phase=%.3f stroke=%.2f snow_load=%.3f sheltered=%d native_hidden=%d rain_layer=%d snow_layer=%d first_wait=%.2f previous_cycle=%.2f"),
        SweepPhase, StrokeSeconds, GlassSnow, bTunnelSheltered, bHidParkedWipers, Precipitation->IsVisible(), SnowPrecipitation->IsVisible(), FirstSweepWait, PreviousCycle * StrokeSeconds);
}
#endif

void ACarPicoWeather::ApplyWeather()
{
    if (!Parameters)
    {
        return;
    }
    const FWeatherState State = bShowroomVisible ? Current : FWeatherState{};
    Parameters->SetScalarParameterValue(TEXT("Cloud Coverage"), State.Air.X);
    Parameters->SetScalarParameterValue(TEXT("Raining"), State.Air.Y);
    Parameters->SetScalarParameterValue(TEXT("Snowing"), State.Air.Z);
    Parameters->SetScalarParameterValue(TEXT("Fog"), State.Air.W);
    Parameters->SetScalarParameterValue(TEXT("Wet"), State.Surface.X);
    Parameters->SetScalarParameterValue(TEXT("Snowy"), State.Surface.Y);
    Parameters->SetScalarParameterValue(TEXT("Dusty"), State.Surface.Z);
    Parameters->SetScalarParameterValue(TEXT("Sand/Dust"), State.Surface.W);

    const float Storm = FMath::Max3(State.Air.Y, State.Air.Z, State.Surface.W);
    const float CloudShade = FMath::Max(FMath::SmoothStep(0.18f, 0.95f, State.Air.X), State.Air.W * 0.76f);
    const float CoolSky = FMath::Max(Storm, CloudShade * 0.75f);
    const bool bUseContactShadow = SoftShadow && bShowroomVisible &&
        (bProjectMobileShadow || State.Air.X >= 0.70f || Storm >= 0.65f);
    if (bUseContactShadow)
    {
        if (auto* ShadowMaterial = Cast<UMaterialInstanceDynamic>(SoftShadow->GetMaterial(0)))
        {
            const FVector Ray = Sun.IsValid() ? Sun->GetForwardVector() : MorningSun.Vector();
            const FVector Offset = Ray / FMath::Max(-Ray.Z, 0.18) * 111.0;
            ShadowMaterial->SetVectorParameterValue(ShadowProjectionParameter,
                FLinearColor(Offset.X, Offset.Y, 0.0f));
            ShadowMaterial->SetScalarParameterValue(ShadowDirectionalityParameter,
                1.0f - FMath::Max(Storm, CloudShade));
        }
    }
    if (SoftShadow && SoftShadow->IsVisible() != bUseContactShadow)
    {
        SoftShadow->SetVisibility(bUseContactShadow);
        UE_LOG(LogTemp, Display, TEXT("PicoWeather contact shadow=%d"), bUseContactShadow);
    }
    if (UDirectionalLightComponent* Light = Sun.Get())
    {
        const bool bCastShadows = bShowroomSunCastsShadows && bUseDynamicMobileSun && !bUseContactShadow;
        if (Light->CastShadows != bCastShadows)
        {
            Light->SetCastShadows(bCastShadows);
        }
        SunIntensity = FMath::Lerp(2.75f, 0.52f, FMath::Max(Storm, CloudShade));
        Light->SetIntensity(SunIntensity + Flash * 0.85f);
        Light->SetLightColor(FMath::Lerp(FLinearColor(1.0f, 0.94f, 0.87f),
            FLinearColor(0.58f, 0.73f, 1.0f), CoolSky * 0.78f));
        Light->SetSpecularScale(FMath::Lerp(0.55f, 0.24f, CoolSky));
    }
    if (USkyLightComponent* Light = Skylight.Get())
    {
        Light->SetIntensity(FMath::Lerp(1.02f, 1.17f, CoolSky));
        Light->SetLightColor(FMath::Lerp(FLinearColor::White, FLinearColor(0.72f, 0.82f, 1.0f), CoolSky));
    }
    if (UExponentialHeightFogComponent* HeightFog = Fog.Get())
    {
        // Leave the car readable while the storm softens the mountains and distant salt flats.
        const float WeatherHaze = FMath::Max(State.Air.Y * 0.018f, State.Air.Z * 0.022f);
        const float DenseFog = FMath::Square(FMath::Square(State.Air.W)) * 0.19f;
        const float Density = FMath::Max3(DenseFog, WeatherHaze, State.Surface.W * 0.034f);
        const FLinearColor OvercastHaze = FMath::Lerp(
            FLinearColor(0.38f, 0.47f, 0.62f), FLinearColor(0.28f, 0.37f, 0.54f), CoolSky);
        const FLinearColor Color = FMath::Lerp(
            FMath::Lerp(OvercastHaze, FLinearColor(0.25f, 0.34f, 0.48f), State.Air.W),
            FLinearColor(0.66f, 0.43f, 0.25f), State.Surface.W);
        const bool bSettled = TransitionTime >= TransitionDuration;
        if (!bFogInitialized || !FMath::IsNearlyEqual(Density, AppliedFogDensity, bSettled ? 0.0f : 0.0015f))
        {
            HeightFog->SetFogDensity(Density);
            AppliedFogDensity = Density;
        }
        if (!bFogInitialized || !Color.Equals(AppliedFogColor, bSettled ? 0.0f : 0.025f))
        {
            HeightFog->SetFogInscatteringColor(Color);
            AppliedFogColor = Color;
        }
        bFogInitialized = true;
    }
}

void ACarPicoWeather::UpdateLightning()
{
    float NewFlash = 0.0f;
    const double Now = GetWorld()->GetTimeSeconds();
    if (!bShowroomVisible || !bThunderstorm)
    {
        ThunderAt = -1.;
        if (ThunderAudio->IsPlaying()) { ThunderAudio->Stop(); }
    }
    if (ThunderAt >= 0. && Now >= ThunderAt)
    {
        ThunderAt = -1.;
        ThunderAudio->Play();
        UE_LOG(LogTemp, Display, TEXT("PicoWeather thunder playing=%d sound=%s"), ThunderAudio->IsPlaying(), *GetNameSafe(ThunderSound));
    }
    if (bShowroomVisible && bThunderstorm)
    {
        const double Elapsed = GetWorld()->GetTimeSeconds() - NextLightningTime;
        if (Elapsed >= LightningDuration)
        {
            NextLightningTime = GetWorld()->GetTimeSeconds() + 14.0;
        }
        else if (Elapsed >= 0.0)
        {
            NewFlash = (1.0f - FMath::SmoothStep(0.03f, LightningDuration, float(Elapsed))) *
                FMath::SmoothStep(0.0f, 0.06f, float(Elapsed)) * 0.36f;
        }
    }
    if (NewFlash > .01f && Flash <= .01f)
    {
        if (auto* Player = GetWorld()->GetFirstPlayerController(); Player && Player->PlayerCameraManager)
        {
            const auto* Camera = Player->PlayerCameraManager.Get();
            const FRotator Bearing(0., Camera->GetCameraRotation().Yaw + FMath::FRandRange(-21.f, 21.f), 0.);
            LightningBolt->SetWorldLocationAndRotation(Camera->GetCameraLocation() + Bearing.Vector() * 16500., Bearing);
            LightningBolt->SetVisibility(!bTunnelSheltered);
            ThunderAt = Now + .65;
            UE_LOG(LogTemp, Display, TEXT("PicoWeather lightning visible=%d segments=%d"), LightningBolt->IsVisible(), LightningBolt->GetInstanceCount());
        }
    }
    if (NewFlash <= .01f && LightningBolt->IsVisible()) { LightningBolt->SetVisibility(false); }
    if (!Parameters || (NewFlash != 0.f && FMath::IsNearlyEqual(NewFlash, Flash, 0.002f)) || NewFlash == Flash)
    {
        return;
    }
#if !UE_BUILD_SHIPPING
    if (Flash == 0.0f && NewFlash > 0.0f)
    {
        UE_LOG(LogTemp, Display, TEXT("PicoWeather thunderstorm flash"));
    }
#endif
    Flash = NewFlash;
    Parameters->SetVectorParameterValue(TEXT("Lightning Color"),
        FLinearColor(Flash * 0.68f, Flash * 0.82f, Flash, 0.0f));
    if (UDirectionalLightComponent* Light = Sun.Get())
    {
        Light->SetIntensity(SunIntensity + Flash * 0.85f);
    }
}

void ACarPicoWeather::SetTunnelSheltered(bool bSheltered)
{
    if (bSheltered != bTunnelSheltered)
    {
        bTunnelSheltered = bSheltered;
        UpdatePrecipitation();
        SetActorTickEnabled(true);
        UE_LOG(LogTemp, Display, TEXT("PicoWeather tunnel shelter=%d"), bTunnelSheltered);
    }
}

void ACarPicoWeather::UpdatePrecipitation()
{
    const bool bVisible = bShowroomVisible && !bTunnelSheltered && ParticleMesh && ParticleMaterial &&
        FMath::Max(Current.Air.Y, Current.Air.Z) > 0.02f && Target.Surface.W <= 0.02f &&
        FMath::Max(Current.Air.Y, Current.Air.Z) >= Current.Surface.W;
    const bool bRain = Current.Air.Y >= Current.Air.Z;
    UInstancedStaticMeshComponent* Active = bRain ? Precipitation.Get() : SnowPrecipitation.Get();
    const APlayerController* Player = bVisible ? GetWorld()->GetFirstPlayerController() : nullptr;
    const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
    if (Camera)
    {
        const FVector Center = Camera->GetCameraLocation();
        if (!Active->IsVisible() || FVector::DistSquared(Center, Active->GetComponentLocation()) > FMath::Square(200.0))
        {
            Active->SetWorldLocation(Center);
        }
    }
    for (UInstancedStaticMeshComponent* Layer : {Precipitation.Get(), SnowPrecipitation.Get()})
    {
        const bool bShowLayer = bVisible && Layer == Active;
        if (Layer->IsVisible() != bShowLayer)
        {
            Layer->SetVisibility(bShowLayer);
        }
    }
}

void ACarPicoWeather::BuildPrecipitation(UInstancedStaticMeshComponent& Layer, bool bRain)
{
    Layer.SetStaticMesh(ParticleMesh);
    Layer.SetMaterial(0, ParticleMaterial);
    TArray<FTransform> Instances;
    Instances.Reserve(ParticleCount);
    FRandomStream Random(72);
    for (int32 Index = 0; Index < ParticleCount; ++Index)
    {
        const FVector Position(Random.FRandRange(-PrecipitationRadius, PrecipitationRadius),
            Random.FRandRange(-PrecipitationRadius, PrecipitationRadius),
            Random.FRandRange(-190.0f, 190.0f));
        const FRotator Facing(90.0, Random.FRandRange(0.0f, 360.0f), 0.0);
        const float Size = Random.FRandRange(0.75f, 1.28f);
        const FVector Scale = bRain ? FVector(0.20, 0.038, 1.0) : FVector(0.036, 0.059, 1.0);
        Instances.Emplace(Facing, Position, Scale * Size);
    }
    Layer.AddInstances(Instances, false, false, false);
}
