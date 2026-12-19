#pragma once

#include "Blueprint/UserWidget.h"
#include "GameFramework/Actor.h"
#include "Types/SlateEnums.h"
#include "CarConfiguratorWeather.generated.h"

class UComboBoxString;

UCLASS()
class ACarConfiguratorWeather final : public AActor
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "Weather")
    bool SelectWeatherPreset(UObject* Preset);

    UPROPERTY(EditInstanceOnly, Category = "Weather")
    TObjectPtr<AActor> WeatherActor;

    UPROPERTY(EditInstanceOnly, Category = "Weather")
    TArray<TObjectPtr<UObject>> WeatherPresets;

    UPROPERTY(EditInstanceOnly, Category = "Weather", meta = (ClampMin = "0"))
    float TransitionSeconds = 2.0f;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void AddWeatherMenu();

    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> WeatherMenu;
};

UCLASS()
class UCarConfiguratorWeatherMenu final : public UUserWidget
{
    GENERATED_BODY()

public:
    void InitializeWeatherMenu(ACarConfiguratorWeather* InWeatherController, UObject* InitialPreset);

private:
    UFUNCTION()
    UWidget* GenerateWeatherOption(FString Option);

    UFUNCTION()
    void OnWeatherSelected(FString SelectedItem, ESelectInfo::Type SelectionType);

    UPROPERTY(Transient)
    TObjectPtr<ACarConfiguratorWeather> WeatherController;

    UPROPERTY(Transient)
    TObjectPtr<UComboBoxString> WeatherPicker;

    int32 ActiveIndex = INDEX_NONE;
};
