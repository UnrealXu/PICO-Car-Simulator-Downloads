#include "CarConfiguratorWeather.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogCarConfiguratorWeather, Log, All);

namespace
{
const FName ChangeWeatherName(TEXT("Change Weather"));
const FName WeatherPropertyName(TEXT("Weather"));
const FLinearColor PanelColor(0.017f, 0.022f, 0.03f, 0.94f);
const FLinearColor ControlColor(0.045f, 0.059f, 0.08f);
const FLinearColor HighlightColor(0.085f, 0.17f, 0.24f);
const FLinearColor TextColor(0.91f, 0.94f, 0.98f);

FString GetPresetLabel(const UObject& Preset)
{
    static const TMap<FName, FString> Labels = {
        {TEXT("Clear_Skies"), TEXT("Clear skies")},
        {TEXT("Partly_Cloudy"), TEXT("Partly cloudy")},
        {TEXT("Rain_Light"), TEXT("Light rain")},
        {TEXT("Rain_Thunderstorm"), TEXT("Thunderstorm")},
        {TEXT("Snow_Light"), TEXT("Light snow")},
        {TEXT("Snow_Blizzard"), TEXT("Blizzard")},
        {TEXT("Sand_Dust_Calm"), TEXT("Dust haze")},
        {TEXT("Sand_Dust_Storm"), TEXT("Dust storm")},
    };
    const FString* Label = Labels.Find(Preset.GetFName());
    return Label ? *Label : Preset.GetName().Replace(TEXT("_"), TEXT(" "));
}
}

void ACarConfiguratorWeather::BeginPlay()
{
    Super::BeginPlay();
    GetWorldTimerManager().SetTimerForNextTick(this, &ACarConfiguratorWeather::AddWeatherMenu);
}

void ACarConfiguratorWeather::AddWeatherMenu()
{
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (!Player || !Player->IsLocalController() || !IsValid(WeatherActor) || WeatherPresets.IsEmpty())
    {
        return;
    }

    const FObjectPropertyBase* WeatherProperty =
        FindFProperty<FObjectPropertyBase>(WeatherActor->GetClass(), WeatherPropertyName);
    UObject* InitialPreset = WeatherProperty ? WeatherProperty->GetObjectPropertyValue_InContainer(WeatherActor) : nullptr;
    UCarConfiguratorWeatherMenu* Menu = CreateWidget<UCarConfiguratorWeatherMenu>(Player);
    if (Menu)
    {
        Menu->InitializeWeatherMenu(this, InitialPreset);
        WeatherMenu = Menu;
        WeatherMenu->AddToViewport(1);
    }
}

void ACarConfiguratorWeather::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (WeatherMenu)
    {
        WeatherMenu->RemoveFromParent();
        WeatherMenu = nullptr;
    }
    Super::EndPlay(EndPlayReason);
}

bool ACarConfiguratorWeather::SelectWeatherPreset(UObject* Preset)
{
    if (!IsValid(WeatherActor) || !IsValid(Preset) || !WeatherPresets.Contains(Preset))
    {
        return false;
    }

    // UDW is a Blueprint asset. Its public Change Weather function owns the transition.
    UFunction* ChangeWeather = WeatherActor->FindFunction(ChangeWeatherName);
    if (!ChangeWeather || ChangeWeather->NumParms != 2)
    {
        UE_LOG(LogCarConfiguratorWeather, Warning, TEXT("UDW Change Weather function is unavailable or its signature changed."));
        return false;
    }

    FStructOnScope Parameters(ChangeWeather);
    uint8* ParameterMemory = Parameters.GetStructMemory();
    bool bHasPreset = false;
    bool bHasDuration = false;
    for (TFieldIterator<FProperty> It(ChangeWeather); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
    {
        if (const FObjectPropertyBase* Property = CastField<FObjectPropertyBase>(*It);
            Property && Preset->IsA(Property->PropertyClass))
        {
            Property->SetObjectPropertyValue_InContainer(ParameterMemory, Preset);
            bHasPreset = true;
        }
        else if (const FNumericProperty* Duration = CastField<FNumericProperty>(*It);
            Duration && Duration->IsFloatingPoint())
        {
            Duration->SetFloatingPointPropertyValue(Duration->ContainerPtrToValuePtr<void>(ParameterMemory),
                FMath::Max(0.0f, TransitionSeconds));
            bHasDuration = true;
        }
    }
    if (!bHasPreset || !bHasDuration)
    {
        UE_LOG(LogCarConfiguratorWeather, Warning, TEXT("UDW Change Weather received unexpected parameter types."));
        return false;
    }

    WeatherActor->ProcessEvent(ChangeWeather, ParameterMemory);
    UE_LOG(LogCarConfiguratorWeather, Display, TEXT("Selected UDS preset %s"), *Preset->GetName());
    return true;
}

void UCarConfiguratorWeatherMenu::InitializeWeatherMenu(ACarConfiguratorWeather* InWeatherController, UObject* InitialPreset)
{
    WeatherController = InWeatherController;
    SetVisibility(ESlateVisibility::SelfHitTestInvisible);

    UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
    WidgetTree->RootWidget = Canvas;

    // The configurator scales its full HUD to fit the viewport. Keep this compact menu at a readable size.
    UScaleBox* ReadableScale = WidgetTree->ConstructWidget<UScaleBox>();
    ReadableScale->SetStretch(EStretch::UserSpecified);
    ReadableScale->SetUserSpecifiedScale(1.0f);
    ReadableScale->SetIgnoreInheritedScale(true);
    UCanvasPanelSlot* PanelSlot = Canvas->AddChildToCanvas(ReadableScale);
    PanelSlot->SetAnchors(FAnchors(1.0f, 0.0f));
    PanelSlot->SetAlignment(FVector2D(1.0, 0.0));
    PanelSlot->SetPosition(FVector2D(-24.0, 24.0));
    PanelSlot->SetAutoSize(true);

    USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>();
    PanelSize->SetWidthOverride(192.0f);
    ReadableScale->SetContent(PanelSize);

    UBorder* Panel = WidgetTree->ConstructWidget<UBorder>();
    Panel->SetBrushColor(PanelColor);
    Panel->SetPadding(FMargin(12.0f, 9.0f));
    PanelSize->SetContent(Panel);

    UVerticalBox* Controls = WidgetTree->ConstructWidget<UVerticalBox>();
    Panel->SetContent(Controls);
    UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
    Label->SetText(NSLOCTEXT("CarConfigurator", "WeatherLabel", "Weather"));
    Label->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13));
    Label->SetColorAndOpacity(FSlateColor(TextColor));
    Controls->AddChildToVerticalBox(Label)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));

    WeatherPicker = WidgetTree->ConstructWidget<UComboBoxString>(UComboBoxString::StaticClass(), TEXT("WeatherPresetPicker"));
    FComboBoxStyle ComboStyle = WeatherPicker->GetWidgetStyle();
    FComboButtonStyle ButtonStyle = ComboStyle.ComboButtonStyle;
    FButtonStyle TriggerStyle = ButtonStyle.ButtonStyle;
    TriggerStyle.SetNormal(FSlateColorBrush(ControlColor));
    TriggerStyle.SetHovered(FSlateColorBrush(HighlightColor));
    TriggerStyle.SetPressed(FSlateColorBrush(HighlightColor));
    ButtonStyle.SetButtonStyle(TriggerStyle);
    ButtonStyle.SetMenuBorderBrush(FSlateColorBrush(PanelColor));
    ButtonStyle.DownArrowImage.TintColor = FSlateColor(TextColor);
    ComboStyle.SetComboButtonStyle(ButtonStyle);
    WeatherPicker->SetWidgetStyle(ComboStyle);

    FTableRowStyle RowStyle = WeatherPicker->GetItemStyle();
    RowStyle.SetEvenRowBackgroundHoveredBrush(FSlateColorBrush(HighlightColor));
    RowStyle.SetOddRowBackgroundHoveredBrush(FSlateColorBrush(HighlightColor));
    RowStyle.SetActiveBrush(FSlateColorBrush(HighlightColor));
    RowStyle.SetInactiveBrush(FSlateColorBrush(ControlColor));
    WeatherPicker->SetItemStyle(RowStyle);
    WeatherPicker->SetContentPadding(FMargin(4.0f, 2.0f));
    WeatherPicker->SetMaxListHeight(260.0f);
    WeatherPicker->OnGenerateWidgetEvent.BindDynamic(this, &UCarConfiguratorWeatherMenu::GenerateWeatherOption);
    Controls->AddChildToVerticalBox(WeatherPicker);
    for (const UObject* Preset : WeatherController->WeatherPresets)
    {
        WeatherPicker->AddOption(Preset ? GetPresetLabel(*Preset) : FString());
    }
    ActiveIndex = WeatherController->WeatherPresets.IndexOfByKey(InitialPreset);
    if (ActiveIndex != INDEX_NONE)
    {
        WeatherPicker->SetSelectedIndex(ActiveIndex);
    }
    WeatherPicker->OnSelectionChanged.AddDynamic(this, &UCarConfiguratorWeatherMenu::OnWeatherSelected);
}

UWidget* UCarConfiguratorWeatherMenu::GenerateWeatherOption(FString Option)
{
    UBorder* Row = WidgetTree->ConstructWidget<UBorder>();
    Row->SetBrushColor(FLinearColor::Transparent);
    Row->SetPadding(FMargin(6.0f, 4.0f));

    UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>();
    Text->SetText(FText::FromString(Option));
    Text->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14));
    Text->SetColorAndOpacity(FSlateColor(TextColor));
    Row->SetContent(Text);
    return Row;
}

void UCarConfiguratorWeatherMenu::OnWeatherSelected(FString SelectedItem, ESelectInfo::Type SelectionType)
{
    const int32 Index = WeatherPicker->FindOptionIndex(SelectedItem);
    if (Index == ActiveIndex || !WeatherController->WeatherPresets.IsValidIndex(Index))
    {
        return;
    }

    if (WeatherController->SelectWeatherPreset(WeatherController->WeatherPresets[Index]))
    {
        ActiveIndex = Index;
    }
    else if (ActiveIndex != INDEX_NONE)
    {
        WeatherPicker->SetSelectedIndex(ActiveIndex);
    }
}
