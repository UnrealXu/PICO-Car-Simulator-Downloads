#pragma once

#include "GameFramework/Actor.h"
#include "CarPicoWeather.generated.h"

class UDirectionalLightComponent;
class UExponentialHeightFogComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialParameterCollection;
class UMaterialParameterCollectionInstance;
class USkyLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class ACarPicoWeather final : public AActor
{
    GENERATED_BODY()

public:
    ACarPicoWeather();
    int32 GetPresetCount() const { return Presets.Num(); }
    int32 GetSelectedIndex() const { return SelectedIndex; }
    FName GetPresetId(int32 Index) const { return Presets.IsValidIndex(Index) && Presets[Index] ? Presets[Index]->GetFName() : NAME_None; }
    FText GetPresetLabel(int32 Index) const;
    float GetCabinDaylight() const
    {
        return 1.0f - FMath::Max(FMath::Max(Current.Air.X, Current.Air.Y), Current.Air.Z);
    }
    bool SelectPreset(int32 Index);
    bool NeedsRoadHeadlights() const { return Current.Air.Y > .08f || Current.Air.Z > .12f || Current.Air.W > .42f; }
    bool HasDensePrecipitationSelected() const { return Target.Air.Y >= .5f || Target.Air.Z >= .5f; }
    void SetTunnelSheltered(bool bSheltered);
    void SetShowroomVisible(bool bVisible);
    void SetShadowVehicle(AActor* Vehicle);
    void SetMobileShadowProfile(bool bDynamicSun, bool bProjectOnGround);
#if !UE_BUILD_SHIPPING
    bool SetComparisonSunRotation(const FRotator& Rotation);
    void LogShadowState() const;
    void LogWindshieldState() const;
#endif

protected:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

private:
    struct FWeatherState
    {
        // Cloud cover, rain, snow, fog.
        FVector4f Air = FVector4f::Zero();
        // Wetness, snow cover, dust cover, airborne dust.
        FVector4f Surface = FVector4f::Zero();
    };

    void ApplyWeather();
    void UpdateLightning();
    void UpdateWindshield(float DeltaSeconds);
    void UpdatePrecipitation();
    void BuildPrecipitation(UInstancedStaticMeshComponent& Layer, bool bRain);

    UPROPERTY(EditInstanceOnly, Category = "Weather")
    TArray<TObjectPtr<UObject>> Presets;

    UPROPERTY(EditInstanceOnly, Category = "Weather")
    TObjectPtr<UMaterialParameterCollection> WeatherParameters;

    UPROPERTY(EditInstanceOnly, Category = "Weather")
    TObjectPtr<UStaticMesh> ParticleMesh;

    UPROPERTY(EditInstanceOnly, Category = "Weather")
    TObjectPtr<UMaterialInterface> ParticleMaterial;

    UPROPERTY(VisibleAnywhere, Category = "Weather")
    TObjectPtr<UInstancedStaticMeshComponent> Precipitation;

    UPROPERTY(VisibleAnywhere, Category = "Weather")
    TObjectPtr<UInstancedStaticMeshComponent> SnowPrecipitation;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> SoftShadow;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialParameterCollectionInstance> Parameters;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialParameterCollectionInstance> WindshieldParameters;

    TWeakObjectPtr<UStaticMeshComponent> ParkedWipers;
    bool bHidParkedWipers = false;
    float SweepPhase = -1.0f;
    float FirstSweepWait = 0.0f;
    static constexpr float StrokeSeconds = 1.5f;
    float PreviousCycle = 1000.0f;
    float GlassSnow = 0.0f;
    TWeakObjectPtr<UDirectionalLightComponent> Sun;
    TWeakObjectPtr<USkyLightComponent> Skylight;
    TWeakObjectPtr<UExponentialHeightFogComponent> Fog;

    FWeatherState Current;
    FWeatherState From;
    FWeatherState Target;
    float TransitionTime = 2.0f;
    int32 SelectedIndex = INDEX_NONE;
    bool bShowroomVisible = true;
    bool bTunnelSheltered = false;
    bool bUseDynamicMobileSun = true;
    bool bProjectMobileShadow = false;
    double NextLightingSearchTime = 0.0;
    float SunIntensity = 2.75f;
    float AppliedFogDensity = -1.0f;
    FLinearColor AppliedFogColor = FLinearColor::Transparent;
    bool bFogInitialized = false;
    double NextLightningTime = 0.0;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> LightningBolt;
    UPROPERTY()
    TObjectPtr<class USoundWave> ThunderSound;
    UPROPERTY()
    TObjectPtr<class UAudioComponent> ThunderAudio;
    double ThunderAt = -1.0;
    float Flash = 0.0f;
    bool bThunderstorm = false;
    bool bShowroomSunCastsShadows = false;
};
