#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "CarExplodedView.generated.h"

class AActor;
class UMeshComponent;

UCLASS()
class UCarExplodedView final : public UObject
{
    GENERATED_BODY()

public:
    bool Open(AActor& Vehicle);
    void RefreshAppearance();
    void SetModelVisible(bool bVisible);
    void BeginClose();
    void Close();
    bool IsOpen() const { return Preview.IsValid(); }
    bool IsClosing() const { return bClosing; }
    bool IsReturning() const { return bReturning; }
    void Update(float DeltaSeconds);
    void SetStage(int32 InStage);
    int32 GetStage() const { return Stage; }
    void SelectGroup(int32 InGroup);
    void ToggleIsolation();
    bool IsIsolated() const { return bIsolated; }
    int32 GetSelection() const { return Selection; }
    int32 GetNarrationClip() const;
    int32 GetGroupPartCount(int32 Group) const;
    FText GetSelectionLabel() const;
    FText GetSelectionDescription() const;
    TOptional<FVector> GetSelectionAnchor() const;
    static int32 GetGroupCount();
    static FText GetGroupLabel(int32 Group);
    static FName GetGroupIcon(int32 Group);

    bool SelectAt(const FVector& Origin, const FVector& Direction);
    bool BeginDrag(const FVector& Origin, const FVector& Direction, const FVector& Grip, int32 Hand);
    void UpdateDrag(const FVector& Grip);
    void EndDrag() { Drag.Reset(); }
    bool IsDragging() const { return Drag.IsSet(); }
    int32 GetDragHand() const { return Drag ? Drag->Hand : INDEX_NONE; }

#if !UE_BUILD_SHIPPING
    void LogState() const;
    bool GetTestRay(FVector& Origin, FVector& Direction) const;
#endif

private:
    struct FPart
    {
        TWeakObjectPtr<UMeshComponent> Mesh;
        TWeakObjectPtr<UMeshComponent> Original;
        FTransform Home;
        FBox LocalBounds = FBox(ForceInit);
        FVector DetailOffset = FVector::ZeroVector;
        FVector ManualOffset = FVector::ZeroVector;
        FVector ReturnStart = FVector::ZeroVector;
        FText DetailLabel;
        int32 Group = INDEX_NONE;
        int32 WheelPart = INDEX_NONE;
    };

    struct FDrag
    {
        int32 Part;
        int32 Hand;
        FVector StartGrip;
        TArray<FVector> StartOffsets;
    };

    void CopyParts(AActor& Vehicle, AActor& Actor);
    int32 Pick(const FVector& Origin, const FVector& Direction, FVector* LocalHit = nullptr) const;
    void SelectPart(int32 Part, const FVector& LocalHit);
    void UpdateVisibility();
    FVector PositionFor(const FPart& Part) const;

    UPROPERTY(Transient)
    TObjectPtr<class UMaterialInstanceDynamic> SelectionMaterial;
    TWeakObjectPtr<AActor> Source;
    TWeakObjectPtr<AActor> Preview;
    TArray<FPart> Parts;
    TOptional<FDrag> Drag;
    int32 Selection = INDEX_NONE;
    int32 SelectedPart = INDEX_NONE;
    int32 Stage = 0;
    float Spread = 0.0f;
    float ReturnFromSpread = 0.0f;
    float ReturnElapsed = 0.0f;
    float ReturnDuration = 0.0f;
    bool bReturning = false;
    bool bClosing = false;
    bool bSourceWasHidden = false;
    bool bIsolated = false;
    bool bLayoutDirty = false;
};
