#include "CarSpatialConfigurator.h"
#include "CarModelComparison.h"
#include "CarVRDrive.h"

#include "Components/MeshComponent.h"
#include "GameFramework/WorldSettings.h"

#define LOCTEXT_NAMESPACE "CarMRVehicle"

namespace
{
constexpr double MinVehicleScale = 0.15;
constexpr double MaxVehicleScale = 1.50;
constexpr float GestureTransitionSeconds = 0.20f;
}

AActor* UCarSpatialConfigurator::GetMRVehicle() const
{
    const auto* Comparison = GetWorld()->GetSubsystem<UCarModelComparison>();
    return Comparison->IsYu7() ? Comparison->GetYu7Actor() : Vehicle.Get();
}

FBox UCarSpatialConfigurator::GetMRVehicleBounds() const
{
    FBox Bounds(ForceInit);
    if (const AActor* Car = GetMRVehicle())
    {
        for (const UMeshComponent* Mesh : TInlineComponentArray<UMeshComponent*>(Car))
        {
            if (Mesh->IsRegistered() && Mesh->IsVisible())
            {
                const FTransform Local = Mesh->GetComponentTransform().GetRelativeTransform(Car->GetActorTransform());
                Bounds += Mesh->CalcBounds(Local).GetBox();
            }
        }
    }
    return Bounds;
}

FVector UCarSpatialConfigurator::GetMRVehiclePivot(const FBox& Bounds)
{
    TOptional<FVector>& CachedPivot = MRVehiclePivots[IsYu7Comparison() ? 1 : 0];
    if (!CachedPivot)
    {
        FVector Pivot = Drive ? Drive->GetAxleMidpoint().Get(Bounds.GetCenter()) : Bounds.GetCenter();
        Pivot.Z = Bounds.Min.Z;
        CachedPivot = Pivot;
    }
    return *CachedPivot;
}

void UCarSpatialConfigurator::ApplyMRVehiclePose(const FTransform& GroundPose, const FVector& LocalPivot)
{
    FTransform ActorPose = GroundPose;
    ActorPose.AddToTranslation(-GroundPose.TransformVector(LocalPivot));
    Vehicle->SetActorTransform(ActorPose, false, nullptr, ETeleportType::TeleportPhysics);
    GetWorld()->GetSubsystem<UCarModelComparison>()->AlignYu7(ActorPose);
    MixedRealityTransform = GroundPose;
}

void UCarSpatialConfigurator::RestoreMRVehiclePose()
{
    if (const FBox Bounds = GetMRVehicleBounds(); Bounds.IsValid)
    {
        const FVector LocalPivot = GetMRVehiclePivot(Bounds);
        FTransform Pose = MixedRealityTransform.Get(ShowroomTransform);
        if (!MixedRealityTransform)
        {
            FVector Location = ShowroomTransform.TransformPosition(LocalPivot);
            Location.Z = RoomTrackingOrigin.GetLocation().Z;
            Pose.SetLocation(Location);
        }
        ApplyMRVehiclePose(Pose, LocalPivot);
    }
}

void UCarSpatialConfigurator::PlaceVehicleAt(FVector Location)
{
    if (!bMixedReality || !MixedRealityTransform)
    {
        return;
    }
    if (const FBox Bounds = GetMRVehicleBounds(); Bounds.IsValid)
    {
        EndMRVehicleGrab();
        Location.Z = RoomTrackingOrigin.GetLocation().Z;
        FTransform Pose = *MixedRealityTransform;
        Pose.SetLocation(Location);
        ApplyMRVehiclePose(Pose, GetMRVehiclePivot(Bounds));
        bPlacingVehicle = false;
        Status = LOCTEXT("Placed", "车辆已摆放");
        UE_LOG(LogTemp, Display, TEXT("CarSpatial placed vehicle at %s"), *Location.ToString());
    }
}

double UCarSpatialConfigurator::GetMRVehicleScale() const
{
    return MixedRealityTransform ? MixedRealityTransform->GetScale3D().X / ShowroomTransform.GetScale3D().X : 1.0;
}

void UCarSpatialConfigurator::SetMRVehicleScale(double Scale)
{
    if (!bMixedReality || !MixedRealityTransform || MRVehicleGrab)
    {
        return;
    }
    if (const FBox Bounds = GetMRVehicleBounds(); Bounds.IsValid)
    {
        FTransform Pose = *MixedRealityTransform;
        Pose.SetScale3D(ShowroomTransform.GetScale3D() * FMath::Clamp(Scale, MinVehicleScale, MaxVehicleScale));
        ApplyMRVehiclePose(Pose, GetMRVehiclePivot(Bounds));
        Status = FText::Format(LOCTEXT("Size", "车辆尺寸 {0}%"), FText::AsNumber(FMath::RoundToInt(100 * GetMRVehicleScale())));
    }
}

void UCarSpatialConfigurator::RotateMRVehicle(double Degrees)
{
    if (!bMixedReality || !MixedRealityTransform || MRVehicleGrab)
    {
        return;
    }
    if (const FBox Bounds = GetMRVehicleBounds(); Bounds.IsValid)
    {
        FTransform Pose = *MixedRealityTransform;
        Pose.SetRotation((FQuat(FVector::UpVector, FMath::DegreesToRadians(Degrees)) * Pose.GetRotation()).GetNormalized());
        ApplyMRVehiclePose(Pose, GetMRVehiclePivot(Bounds));
        Status = LOCTEXT("Turned", "车辆朝向已调整");
    }
}

bool UCarSpatialConfigurator::BeginMRVehicleGrab(const FVector& Origin, const FVector& Direction, int32 Hand, const FVector& Grip)
{
    if (!bMixedReality || bPlacingVehicle || MRVehicleGrab || !MixedRealityTransform)
    {
        return false;
    }
    const FBox Bounds = GetMRVehicleBounds();
    const AActor* Car = GetMRVehicle();
    if (!Bounds.IsValid || !Car)
    {
        return false;
    }
    const double Reach = 8.0 * GetWorld()->GetWorldSettings()->WorldToMeters;
    const FTransform CarPose = Car->GetActorTransform();
    FVector LocalHit, LocalNormal;
    float HitTime;
    if (!FMath::LineExtentBoxIntersection(Bounds, CarPose.InverseTransformPosition(Origin),
        CarPose.InverseTransformPosition(Origin + Direction * Reach), FVector::ZeroVector, LocalHit, LocalNormal, HitTime))
    {
        return false;
    }
    const double Distance = FMath::Max(1.0, HitTime * Reach);
    const bool bController = Hand == INDEX_NONE;
    const double Gain = bController ? 1.0 : FMath::Clamp(Distance / FMath::Max(1.0, FVector::Dist(Origin, Grip)), 1.0, 2.0);
    MRVehicleGrab = FMRVehicleGrab{*MixedRealityTransform, GetMRVehiclePivot(Bounds),
        bController ? Origin + Direction * Distance : Grip, Gain, Distance, Hand};
    MRVehicleGrab->TranslationHold = bController ? 0.0f : GestureTransitionSeconds;
    Status = LOCTEXT("Moving", "移动车辆 · 松手放置");
    return true;
}

void UCarSpatialConfigurator::MoveMRVehicleGrab(const FVector& Grip)
{
    const FMRVehicleGrab& Grab = *MRVehicleGrab;
    FVector Offset = (Grip - Grab.FirstGrip) * Grab.Gain;
    Offset.Z = 0;
    const FVector Position = Grab.Basis.GetLocation() + Offset;
    if (!Position.Equals(MixedRealityTransform->GetLocation(), 0.65))
    {
        FTransform Pose = Grab.Basis;
        Pose.SetLocation(Position);
        ApplyMRVehiclePose(Pose, Grab.LocalPivot);
    }
}

void UCarSpatialConfigurator::UpdateMRVehicleHandGrab(const FVector (&Grips)[2], uint8 Tracked, uint8 Pinched, uint8 Pressed, float DeltaTime)
{
    FMRVehicleGrab& Grab = *MRVehicleGrab;
    if (Grab.Hand == INDEX_NONE)
    {
        return;
    }
    constexpr uint8 BothHands = 3;
    const FVector HandAxis = Grips[1] - Grips[0];
    const double Units = GetWorld()->GetWorldSettings()->WorldToMeters;
    const FVector HorizontalAxis = HandAxis.GetSafeNormal2D(FMath::Square(0.08 * Units));
    if (Grab.HandSpan > 0)
    {
        if (Tracked != BothHands || Pinched == 0)
        {
            EndMRVehicleGrab();
        }
        else if (Pinched != BothHands)
        {
            Grab.Hand = (Pinched & 1) ? 0 : 1;
            Grab.Basis = *MixedRealityTransform;
            Grab.FirstGrip = Grips[Grab.Hand];
            Grab.HandSpan = 0;
            Grab.bSecondHandJoined = false;
            Grab.TranslationHold = GestureTransitionSeconds;
            Status = LOCTEXT("Moving", "移动车辆 · 松手放置");
        }
        else
        {
            // Compare successive headings to preserve direction through a full turn.
            if (!HorizontalAxis.IsZero() && !Grab.LastHorizontalAxis.IsZero())
            {
                const double Delta = FMath::Atan2(FVector::CrossProduct(Grab.LastHorizontalAxis, HorizontalAxis).Z,
                    FVector::DotProduct(Grab.LastHorizontalAxis, HorizontalAxis));
                Grab.TurnRadians = FMath::UnwindRadians(Grab.TurnRadians + Delta);
            }
            // When hands are stacked vertically the heading is ambiguous. Reacquire it without turning.
            Grab.LastHorizontalAxis = HorizontalAxis;
            const double StartScale = Grab.Basis.GetScale3D().X / ShowroomTransform.GetScale3D().X;
            const double Scale = FMath::Clamp(StartScale * HandAxis.Size() / Grab.HandSpan,
                MinVehicleScale, MaxVehicleScale);
            const FQuat Rotation = (FQuat(FVector::UpVector, Grab.TurnRadians) * Grab.Basis.GetRotation()).GetNormalized();
            if (!FMath::IsNearlyEqual(Scale, GetMRVehicleScale(), 0.004) ||
                Rotation.AngularDistance(MixedRealityTransform->GetRotation()) > FMath::DegreesToRadians(0.4))
            {
                FTransform Pose = Grab.Basis;
                Pose.SetScale3D(ShowroomTransform.GetScale3D() * Scale);
                Pose.SetRotation(Rotation);
                ApplyMRVehiclePose(Pose, Grab.LocalPivot);
            }
        }
        return;
    }

    if (!(Pinched & (1 << Grab.Hand)))
    {
        EndMRVehicleGrab();
        return;
    }
    const uint8 Other = 1 << (1 - Grab.Hand);
    const bool bSecondHandWasJoined = Grab.bSecondHandJoined;
    Grab.bSecondHandJoined = (Pinched & Other) && (bSecondHandWasJoined || (Pressed & Other));
    if (Grab.bSecondHandJoined)
    {
        const double Span = HandAxis.Size();
        if (Span >= 0.12 * Units)
        {
            Grab.HandSpan = Span;
            Grab.Basis = *MixedRealityTransform;
            Grab.LastHorizontalAxis = HorizontalAxis;
            Grab.TurnRadians = 0;
            Status = LOCTEXT("TwoHandPose", "双手开合缩放 · 转动双手调整朝向");
        }
        return;
    }
    if (bSecondHandWasJoined)
    {
        Grab.Basis = *MixedRealityTransform;
        Grab.TranslationHold = GestureTransitionSeconds;
    }
    if (Grab.TranslationHold > 0)
    {
        // Ignore hand drift while a second pinch is starting or being released.
        Grab.TranslationHold -= DeltaTime;
        Grab.FirstGrip = Grips[Grab.Hand];
        return;
    }
    MoveMRVehicleGrab(Grips[Grab.Hand]);
}

void UCarSpatialConfigurator::EndMRVehicleGrab()
{
    if (MRVehicleGrab)
    {
        MRVehicleGrab.Reset();
        Status = FText::Format(LOCTEXT("PlacedScale", "车辆已放置 · {0}%"),
            FText::AsNumber(FMath::RoundToInt(100 * GetMRVehicleScale())));
    }
}

#undef LOCTEXT_NAMESPACE
