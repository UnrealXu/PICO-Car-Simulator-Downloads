#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "CarModelComparison.generated.h"

class ACameraActor;
class AActor;
class SWidget;
class UStaticMeshComponent;

UCLASS()
class UCarModelComparison : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    bool Show(AActor* FactoryCar, bool bShowYu7);
    bool IsYu7() const { return bYu7; }
    AActor* GetYu7Actor() const { return Yu7Actor; }
    FTransform GetYu7ModelTransform() const;
    void AlignYu7(const FTransform& FactoryPose);
    bool GetYu7View(int32 Index, FVector& Location, FRotator& Rotation) const;

    void OnWorldBeginPlay(UWorld& World) override;
    void Deinitialize() override;
    bool SetDesktopModel(bool bShowYu7);
    bool SetDesktopView(int32 Index);

private:
    UPROPERTY(Transient)
    TObjectPtr<AActor> Yu7Actor;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Yu7Body;

    UPROPERTY(Transient)
    TObjectPtr<ACameraActor> DesktopCamera;

    TWeakObjectPtr<AActor> Audi;
    TWeakObjectPtr<AActor> PreviousDesktopView;
    TSharedPtr<SWidget> DesktopOverlay;
    bool bYu7 = false;
    bool bAudiWasHidden = false;
    bool bAudiHadCollision = false;
};
