#include "CarVRDrive.h"

#include "CarDriveMap.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HeadMountedDisplayTypes.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"

#define LOCTEXT_NAMESPACE "CarVRDrive"

namespace
{
constexpr float StraightHalfLength = 2700.0f;
constexpr float BendRadius = 1450.0f;
constexpr float LaneOffset = 165.0f;
constexpr float ShiftStopSpeed = 12.0f;
constexpr ECarDriveGear AudiLeverOrder[] = {ECarDriveGear::Park, ECarDriveGear::Reverse, ECarDriveGear::Neutral, ECarDriveGear::Drive};

int32 AudiLeverIndex(ECarDriveGear Gear)
{
    switch (Gear)
    {
    case ECarDriveGear::Reverse: return 1;
    case ECarDriveGear::Neutral: return 2;
    case ECarDriveGear::Drive: return 3;
    default: return 0;
    }
}

FVector RightOf(const FVector& Nose)
{
    return FVector::CrossProduct(FVector::UpVector, Nose);
}
}

UCarVRDrive::FDriveHand UCarVRDrive::ReadHand(const FXRHandTrackingState& State, const FTransform& CarTransform, double WorldUnitsPerCm)
{
    constexpr int32 Palm = int32(EHandKeypoint::Palm);
    constexpr int32 Middle = int32(EHandKeypoint::MiddleTip);
    constexpr int32 Index = int32(EHandKeypoint::IndexTip);
    constexpr int32 Thumb = int32(EHandKeypoint::ThumbTip);
    if (!State.bValid || State.TrackingStatus != ETrackingStatus::Tracked ||
        State.HandKeyLocations.Num() != EHandKeypointCount)
    {
        return {};
    }
    const auto& Joints = State.HandKeyLocations;
    const double GripDistance = FVector::Dist(Joints[Palm], Joints[Middle]) / WorldUnitsPerCm;
    const double PinchDistance = FVector::Dist(Joints[Index], Joints[Thumb]) / WorldUnitsPerCm;
    return {CarTransform.InverseTransformPosition(Joints[Palm]),
        CarTransform.InverseTransformPosition((Joints[Index] + Joints[Thumb]) * 0.5),
        CarTransform.InverseTransformPosition(Joints[Index]), GripDistance, PinchDistance,
        true, GripDistance < 8.5, PinchDistance < 2.6};
}

void UCarVRDrive::Initialize(AActor* InCar, const FTransform& InShowroom, bool bInElectric)
{
    Car = InCar;
    Showroom = InShowroom;
    DriveMap = GetWorld()->GetSubsystem<UCarDriveMap>();
    bElectric = bInElectric;
    const FTransform CarPose = Car->GetActorTransform();
    RearAxleLocal = Showroom.InverseTransformPosition(FVector(0.0, -254.49, 32.1));
    FVector RearAxleSum = FVector::ZeroVector;
    for (USceneComponent* Part : TInlineComponentArray<USceneComponent*>(Car))
    {
        const FName Name = Part->GetFName();
        if (Name == TEXT("steeringwheel"))
        {
            Wheel = Part;
            WheelRest = Part->GetRelativeRotation().Quaternion();
        }
        else if (Name == TEXT("SM_shifter"))
        {
            Selector = Part;
            SelectorRest = Part->GetComponentTransform().GetRelativeTransform(Car->GetActorTransform());
        }
        const FString PartName = Name.ToString();
        if (bElectric)
        {
            const auto* Mesh = Cast<UStaticMeshComponent>(Part);
            if (!Mesh || !Mesh->GetStaticMesh())
            {
                continue;
            }
            const FBoxSphereBounds Bounds = Mesh->GetStaticMesh()->GetBounds();
            const FVector Center = CarPose.InverseTransformPosition(Part->GetComponentTransform().TransformPosition(Bounds.Origin));
            if (Name == TEXT("Yu7Steering"))
            {
                Wheel = Part;
                ElectricWheelCenter = Center;
                ElectricWheelRest = Part->GetComponentTransform().GetRelativeTransform(CarPose);
            }
            else if (PartName.StartsWith(TEXT("Yu7Front")) || PartName.StartsWith(TEXT("Yu7Rear")))
            {
                const bool bFront = PartName.StartsWith(TEXT("Yu7Front"));
                Wheels.Add({Part, Part->GetComponentTransform().GetRelativeTransform(CarPose), Center, bFront});
                if (!bFront)
                {
                    RearAxleSum += Center;
                }
                TireRadiusCm = Bounds.BoxExtent.Z;
            }
            continue;
        }
        if (PartName.EndsWith(TEXT("tire")) && (PartName.StartsWith(TEXT("L_")) || PartName.StartsWith(TEXT("R_"))))
        {
            const bool bFront = PartName.Contains(TEXT("front"));
            const float Side = PartName.StartsWith(TEXT("L_")) ? 78.9f : -78.9f;
            const FVector Center = Showroom.InverseTransformPosition(FVector(Side, bFront ? 20.49f : -254.49f, 32.1f));
            Wheels.Add({Part, Part->GetComponentTransform().GetRelativeTransform(Car->GetActorTransform()), Center, bFront});
        }
    }
    if (bElectric && Wheel.IsValid() && Wheels.Num() == 4)
    {
        WheelbaseCm = 300.0f;
        RearAxleLocal = RearAxleSum * 0.5;
        ElectricSelectorCenter = ElectricWheelCenter + FVector(-6.0, -22.0, 0.0);
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
        if (Cube && Base)
        {
            auto* Stalk = NewObject<UStaticMeshComponent>(Car, TEXT("Yu7ColumnSelector"));
            Stalk->SetMobility(EComponentMobility::Movable);
            Stalk->SetupAttachment(Car->GetRootComponent());
            Stalk->SetStaticMesh(Cube);
            Stalk->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Stalk->SetCastShadow(false);
            auto* Finish = UMaterialInstanceDynamic::Create(Base, Stalk);
            Finish->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.022f, 0.025f, 0.028f));
            Stalk->SetMaterial(0, Finish);
            SelectorRest = FTransform(FQuat::Identity, ElectricSelectorCenter + FVector(0, 5, 0), FVector(.024, .13, .024));
            Stalk->SetRelativeTransform(SelectorRest);
            Stalk->RegisterComponent();
            Selector = Stalk;
        }
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial drive assets steering=%d selector=%d wheels=%d electric=%d"),
        Wheel.IsValid(), Selector.IsValid(), Wheels.Num(), bElectric);
}

TOptional<FVector> UCarVRDrive::GetAxleMidpoint() const
{
    if (Wheels.Num() != 4)
    {
        return {};
    }
    FVector Midpoint = FVector::ZeroVector;
    for (const FWheelVisual& Tire : Wheels)
    {
        Midpoint += Tire.Center;
    }
    return Midpoint * 0.25;
}

FVector UCarVRDrive::WheelCenter() const
{
    return bElectric ? ElectricWheelCenter : Showroom.InverseTransformPosition(FVector(36.49, -85.92, 86.83));
}

FVector UCarVRDrive::SelectorCenter() const
{
    if (bElectric)
    {
        return ElectricSelectorCenter;
    }
    const FVector Pivot = Showroom.InverseTransformPosition(FVector(0, -96.45, 59.25));
    const FVector Rest = Showroom.InverseTransformPosition(FVector(1.81, -96.64, 64.0));
    return Pivot + FQuat(FVector::RightVector, FMath::DegreesToRadians(AudiSelectorAngle)).RotateVector(Rest - Pivot);
}

FVector UCarVRDrive::WheelPlane() const
{
    return (bElectric ? FVector(0.87, 0, 0.50) : FVector(0.949, 0, 0.315)).GetSafeNormal();
}

FText UCarVRDrive::GetGearLabel() const
{
    if (bParking)
    {
        return LOCTEXT("Parking", "正在停车");
    }
    switch (Gear)
    {
    case ECarDriveGear::Reverse: return LOCTEXT("Reverse", "R 倒车");
    case ECarDriveGear::Neutral: return LOCTEXT("Neutral", "N 空挡");
    case ECarDriveGear::Drive: return LOCTEXT("Drive", "D 前进");
    default: return LOCTEXT("Park", "P 驻车");
    }
}

FText UCarVRDrive::GetInstrumentGear() const
{
    switch (Gear)
    {
    case ECarDriveGear::Reverse: return FText::FromString(TEXT("R"));
    case ECarDriveGear::Neutral: return FText::FromString(TEXT("N"));
    case ECarDriveGear::Drive:
        if (bElectric) { return INVTEXT("D"); }
        return FText::Format(DriveMode == ECarDriveMode::Sport ? INVTEXT("S{0}") : INVTEXT("D{0}"), ForwardRatio + 1);
    default: return FText::FromString(TEXT("P"));
    }
}

void UCarVRDrive::SetDriveMode(ECarDriveMode NewMode)
{
    if (DriveMode != NewMode)
    {
        DriveMode = NewMode;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial drive mode=%d top_kph=%d"), static_cast<int32>(DriveMode), GetDriveModeTopSpeedKph());
    }
}

int32 UCarVRDrive::GetDriveModeTopSpeedKph() const
{
    switch (DriveMode)
    {
    case ECarDriveMode::Comfort: return 70;
    case ECarDriveMode::Sport: return 110;
    default: return 90;
    }
}

FText UCarVRDrive::GetDriveModeLabel() const
{
    switch (DriveMode)
    {
    case ECarDriveMode::Comfort: return LOCTEXT("ModeComfort", "舒适");
    case ECarDriveMode::Sport: return LOCTEXT("ModeSport", "运动");
    default: return LOCTEXT("ModeStandard", "标准");
    }
}

void UCarVRDrive::UpdatePowertrain(float Step, bool bEngineOn, bool bThrottle)
{
    constexpr float IdleRPM = 830.0f;
    constexpr float FinalDriveRatios[] = {14.0f, 8.5f, 5.8f, 4.5f, 3.7f, 3.1f};
    const float WheelRPM = FMath::Abs(Speed) * 60.0f / (2.0f * UE_PI * TireRadiusCm);
    if (bElectric)
    {
        EngineRPM = bEngineOn ? WheelRPM * 9.0f : 0.0f;
        return;
    }
    float TargetRPM = bEngineOn ? IdleRPM : 0.0f;
    if (Gear != ECarDriveGear::Drive)
    {
        ForwardRatio = 0;
    }
    if (bEngineOn && Gear == ECarDriveGear::Drive)
    {
        const float CoupledRPM = WheelRPM * FinalDriveRatios[ForwardRatio];
        const float UpshiftThrottle = DriveMode == ECarDriveMode::Sport ? 2950.0f : (DriveMode == ECarDriveMode::Comfort ? 2250.0f : 2550.0f);
        const float UpshiftCruise = DriveMode == ECarDriveMode::Sport ? 2450.0f : 2150.0f;
        if (CoupledRPM > (bThrottle ? UpshiftThrottle : UpshiftCruise) && ForwardRatio < UE_ARRAY_COUNT(FinalDriveRatios) - 1)
        {
            ++ForwardRatio;
        }
        else if (CoupledRPM < (DriveMode == ECarDriveMode::Sport ? 1420.0f : 1220.0f) && ForwardRatio > 0)
        {
            --ForwardRatio;
        }
        const float ConverterSlip = bThrottle ? FMath::GetMappedRangeValueClamped(FVector2f(0, 35), FVector2f(1050, 280), GetSpeedExactKph()) : 0.0f;
        TargetRPM = FMath::Max(IdleRPM, WheelRPM * FinalDriveRatios[ForwardRatio]) + ConverterSlip;
    }
    else if (bEngineOn && Gear == ECarDriveGear::Reverse)
    {
        TargetRPM = FMath::Max(IdleRPM, WheelRPM * 12.0f) + (bThrottle ? 650.0f : 0.0f);
    }
    EngineRPM = FMath::FInterpTo(EngineRPM, TargetRPM, Step, bEngineOn ? 7.5f : 6.0f);
    if (!bEngineOn && EngineRPM < 5.0f)
    {
        EngineRPM = 0.0f;
    }
}

bool UCarVRDrive::Shift(ECarDriveGear NewGear, bool bEngineOn, bool bBrakeHeld)
{
    if ((bCrashActive && NewGear != ECarDriveGear::Park)
        || bParking || (!bEngineOn && NewGear != ECarDriveGear::Park && NewGear != ECarDriveGear::Neutral)
        || (FMath::Abs(Speed) > ShiftStopSpeed && NewGear != Gear && NewGear != ECarDriveGear::Neutral))
    {
        return false;
    }
    if (bElectric && NewGear != Gear && (NewGear == ECarDriveGear::Drive || NewGear == ECarDriveGear::Reverse)
        && (!bBrakeHeld || FMath::Abs(Speed) > ShiftStopSpeed))
    {
        return false;
    }
    if ((NewGear == ECarDriveGear::Drive || NewGear == ECarDriveGear::Reverse) && !HasRoute())
    {
        PrepareRoute();
        if ((!DriveMap || !DriveMap->GetRoute()) && Road.IsEmpty())
        {
            return false;
        }
        if (!DriveMap || !DriveMap->GetRoute())
        {
            for (UInstancedStaticMeshComponent* Layer : Road)
            {
                Layer->SetVisibility(true);
            }
        }
        bRouteActive = true;
    }
    if (Gear != NewGear)
    {
        Gear = NewGear;
        bGearJustShifted = true;
        if (Gear == ECarDriveGear::Park)
        {
            bEasyDriving = bEasyInputArmed = bEasyHandEngaged = false;
        }
        UpdateParts(false, true, false);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial drive gear=%d speed=%.1f"), int32(Gear), Speed);
    }
    return true;
}

void UCarVRDrive::RequestPark()
{
    bParking = !IsParked();
}

void UCarVRDrive::RecoverFromCrash(const FTransform& SafePose, AActor* Rider, bool bEngineOn)
{
    bCrashActive = false;
    bCrashJustTriggered = false;
    bLastCrashSevere = false;
    LastCrashSpeedKph = 0.0f;
    bParking = false;
    Speed = 0.0f;
    Steering = 0.0f;
    bWheelHeld = false;
    bTwoHandSteering = false;
    bSelectorHeld = false;
    ResetAudiSelector();
    MoveCar(SafePose, Rider);
    if (bEngineOn && HasRoute())
    {
        Shift(ECarDriveGear::Drive, true);
    }
    else
    {
        Gear = ECarDriveGear::Park;
    }
    UpdateParts(true, true, true);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial crash recovered gear=%s"), *GetInstrumentGear().ToString());
}

bool UCarVRDrive::ConsumeRoadEndTriggered()
{
    const bool bTriggered = bRoadEndJustReached;
    bRoadEndJustReached = false;
    return bTriggered;
}

bool UCarVRDrive::ConsumeCrashTriggered()
{
    const bool bTriggered = bCrashJustTriggered;
    bCrashJustTriggered = false;
    return bTriggered;
}

bool UCarVRDrive::ConsumeGearShifted()
{
    const bool bShifted = bGearJustShifted;
    bGearJustShifted = false;
    return bShifted;
}

void UCarVRDrive::SetAudiSelectorHint(const FText& Hint, float Duration)
{
    AudiSelectorHint = Hint;
    AudiSelectorHintTime = Hint.IsEmpty() ? 0.0f : Duration;
}

void UCarVRDrive::StartEasyDriving()
{
    bEasyDriving = bElectric && Gear == ECarDriveGear::Drive;
    bEasyInputArmed = bEasyHandEngaged = bWheelHeld = bSelectorHeld = false;
    SelectorDetents = 0;
}

void UCarVRDrive::ResetAudiSelector()
{
    if (!bElectric)
    {
        bSelectorHeld = bAudiSelectorConsumed = bAudiSelectorNeedsRelease = false;
        bAudiPalmGrabArmed = true;
        AudiSelectorLean = AudiSelectorLostTime = AudiSelectorHintTime = 0.0f;
        AudiSelectorHint = FText::GetEmpty();
    }
}

void UCarVRDrive::UpdateAudiSelector(float Step, bool bEngineOn, const FDriveHand& Right)
{
    constexpr double TravelCm = 2.4;
    if (AudiSelectorHintTime > 0.0f)
    {
        AudiSelectorHintTime -= Step;
        if (AudiSelectorHintTime <= 0.0f)
        {
            AudiSelectorHint = FText::GetEmpty();
        }
    }

    if (bCrashActive)
    {
        bSelectorHeld = false;
        bHandNearSelector = false;
        AudiSelectorLean = 0.0f;
        return;
    }

    if (!Right.bTracked)
    {
        bHandNearSelector = false;
        if (bSelectorHeld && (AudiSelectorLostTime += Step) > 0.35f)
        {
            bSelectorHeld = false;
            bAudiSelectorNeedsRelease = true;
            AudiSelectorLean = 0.0f;
        }
        return;
    }
    const FVector Knob = SelectorCenter();
    bHandNearSelector = FVector::DistSquared(Right.PinchPoint, Knob) < FMath::Square(18.0) ||
        FVector::DistSquared(Right.Palm, Knob) < FMath::Square(18.0);

    const bool bResuming = AudiSelectorLostTime > 0.0f;
    AudiSelectorLostTime = 0.0f;
    bAudiPalmGrabArmed |= Right.GripDistanceCm >= 10.5;

    const bool bStillGripping = bSelectorPinchGrip ? Right.PinchDistanceCm < 4.5 : Right.GripDistanceCm < 11.2;
    if (bAudiSelectorNeedsRelease)
    {
        bAudiSelectorNeedsRelease = bStillGripping;
        return;
    }
    if (!bSelectorHeld)
    {
        const bool bPinchAtKnob = Right.bPinch && FVector::DistSquared(Right.PinchPoint, Knob) < FMath::Square(16.5);
        const bool bGripAtKnob = bAudiPalmGrabArmed && Right.bGrip && FVector::DistSquared(Right.Palm, Knob) < FMath::Square(16.5);
        if (!bPinchAtKnob && !bGripAtKnob)
        {
            return;
        }
        bSelectorHeld = true;
        bSelectorPinchGrip = bPinchAtKnob;
        bAudiSelectorConsumed = false;
        bAudiPalmGrabArmed = false;
        // The index joint stays stable when the thumb briefly moves around the lever.
        AudiSelectorStart = AudiSelectorLast = bSelectorPinchGrip ? Right.IndexTip : Right.Palm;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial Audi selector grabbed pinch=%d gear=%s"), bSelectorPinchGrip, *GetInstrumentGear().ToString());
        return;
    }

    if (!bStillGripping)
    {
        bSelectorHeld = false;
        AudiSelectorLean = 0.0f;
        return;
    }
    const FVector Position = bSelectorPinchGrip ? Right.IndexTip : Right.Palm;
    const FVector Motion = Position - AudiSelectorStart;
    const double Axial = FMath::Abs(Motion.X);
    const double Sideways = FVector2D(Motion.Y, Motion.Z).Size();
    if (Motion.ContainsNaN() || Axial > 32.0 || Sideways > 22.0 ||
        (bResuming && FVector::DistSquared(Position, AudiSelectorLast) > FMath::Square(14.0)))
    {
        bSelectorHeld = false;
        bAudiSelectorNeedsRelease = true;
        AudiSelectorLean = 0.0f;
        return;
    }
    AudiSelectorLast = Position;
    if (bAudiSelectorConsumed)
    {
        return;
    }

    const int32 CurrentIndex = AudiLeverIndex(Gear);
    const int32 Direction = Motion.X >= 0.0 ? 1 : -1;
    const int32 NextIndex = FMath::Clamp(CurrentIndex + Direction, 0, UE_ARRAY_COUNT(AudiLeverOrder) - 1);
    const bool bAlongGate = Axial >= Sideways * 0.40;
    AudiSelectorLean = bAlongGate && NextIndex != CurrentIndex
        ? static_cast<float>(FMath::Clamp(Motion.X / TravelCm, -1.0, 1.0) * 2.5) : 0.0f;
    if (!bAlongGate || Axial < TravelCm)
    {
        return;
    }

    AudiSelectorLean = 0.0f;
    const ECarDriveGear Target = AudiLeverOrder[NextIndex];
    if (Target == Gear)
    {
        bAudiSelectorConsumed = true;
        return;
    }
    const bool bAccepted = Shift(Target, bEngineOn);
    if (bAccepted)
    {
        // Advance the detent origin so users can pull smoothly through P-R-N-D in one fluid motion.
        AudiSelectorStart.X += Direction * TravelCm;
        AudiSelectorStart.Y = Position.Y;
        AudiSelectorStart.Z = Position.Z;
        AudiSelectorHint = FText::GetEmpty();
        AudiSelectorHintTime = 0.0f;
    }
    else
    {
        bAudiSelectorConsumed = true;
        AudiSelectorHint = bParking || FMath::Abs(Speed) > ShiftStopSpeed ? LOCTEXT("AudiShiftStop", "停稳再挂挡") :
            (!bEngineOn ? LOCTEXT("AudiShiftStart", "请先点火") : LOCTEXT("AudiShiftRetry", "请重新挂挡"));
        AudiSelectorHintTime = 2.5f;
    }
    UE_LOG(LogTemp, Display, TEXT("CarSpatial Audi selector direction=%d target=%d gear=%s accepted=%d travel_cm=%.1f speed_kph=%.2f"),
        Direction, int32(Target), *GetInstrumentGear().ToString(), bAccepted, Motion.X, GetSpeedExactKph());
}

void UCarVRDrive::Update(float DeltaTime, bool bEngineOn, const FXRHandTrackingState& Left, const FXRHandTrackingState& Right,
    bool bAllowEasyInput, const FCarKeyboardDrive* Keyboard)
{
    if (!Car || DeltaTime <= 0.0f)
    {
        return;
    }
    const float Step = FMath::Min(DeltaTime, 0.05f);
    const FTransform Pose = Car->GetActorTransform();
    const double WorldUnitsPerCm = GetWorld()->GetWorldSettings()->WorldToMeters / 100.0;
    const FDriveHand L = ReadHand(Left, Pose, WorldUnitsPerCm);
    const FDriveHand R = ReadHand(Right, Pose, WorldUnitsPerCm);
    const float SteeringBefore = Steering;
    const ECarDriveGear GearBefore = Gear;
    const int32 PreviousDetents = SelectorDetents;
    if (Keyboard)
    {
        bWheelHeld = Gear == ECarDriveGear::Drive || Gear == ECarDriveGear::Reverse;
        Steering = FMath::FInterpTo(Steering, bWheelHeld ? Keyboard->Steering * 66.0f : 0.0f, Step, 6.0f);
    }
    else if (bEasyDriving)
    {
        if (!bAllowEasyInput || !R.bTracked)
        {
            bEasyInputArmed = bEasyHandEngaged = false;
        }
        else if (!R.bPinch)
        {
            bEasyInputArmed = true;
            bEasyHandEngaged = false;
        }
        else if (bEasyInputArmed && !bEasyHandEngaged)
        {
            EasyHandCenterY = R.Palm.Y;
            bEasyHandEngaged = true;
        }
        bWheelHeld = bEasyHandEngaged;
        const double Offset = EasyHandCenterY - R.Palm.Y;
        const float Target = bEasyHandEngaged
            ? static_cast<float>(FMath::Sign(Offset) * FMath::Clamp((FMath::Abs(Offset) - 2.0) / 16.0, 0.0, 1.0) * 75.0)
            : 0.0f;
        Steering = FMath::FInterpTo(Steering, Target, Step, 8.0f);
    }
    else
    {
        if (!bElectric)
        {
            UpdateAudiSelector(Step, bEngineOn, R);
        }
        const FVector Center = WheelCenter();
        const FVector ToSelector = R.Palm - SelectorCenter();
        const FVector PinchToSelector = R.PinchPoint - SelectorCenter();
        const bool bPinchAtSelector = bElectric && R.bPinch && PinchToSelector.SizeSquared() <= FMath::Square(12.0);
        const FVector Normal = WheelPlane();
        const FVector Rightward = -FVector::RightVector;
        const FVector WheelUp = FVector::VectorPlaneProject(FVector::UpVector, Normal).GetSafeNormal();
        auto WithinRim = [&](const FDriveHand& Hand, bool bAllowOpenHand = false)
        {
            const FVector Offset = Hand.Palm - Center;
            const double Radius = FVector::VectorPlaneProject(Offset, Normal).Size();
            return Hand.bTracked && (Hand.bGrip || bAllowOpenHand) && FMath::Abs(FVector::DotProduct(Offset, Normal)) < (bElectric ? 9.0 : 11.0)
                && Radius >= (bWheelHeld ? 8.0 : 10.0) && Radius <= (bWheelHeld ? 28.0 : 26.0);
        };
        const bool bUseRight = !bElectric && !bSelectorHeld && (R.bPinch || bWheelHeld || R.bGrip) && WithinRim(R, true);
        const bool bBothOnRim = !bSelectorHeld && (!(bPinchAtSelector && L.bPinch) || bWheelHeld) && WithinRim(L) && WithinRim(R, bUseRight)
            && FVector::DistSquared(L.Palm, R.Palm) > FMath::Square(17.0);
        const FVector Across = R.Palm - L.Palm;
        const double AcrossRight = FVector::DotProduct(Across, Rightward);
        const bool bTwoHands = bBothOnRim && (bWheelHeld || AcrossRight > 8.0);
        if (bTwoHands || bUseRight)
        {
            const FVector GripVector = bTwoHands ? Across : R.Palm - Center;
            const float Angle = FMath::RadiansToDegrees(FMath::Atan2(-FVector::DotProduct(GripVector, WheelUp),
                FVector::DotProduct(GripVector, Rightward)));
            if (!bWheelHeld || bTwoHands != bTwoHandSteering)
            {
                GripAngle = Angle - Steering;
                UE_LOG(LogTemp, Display, TEXT("CarSpatial drive wheel grip acquired hands=%d"), bTwoHands ? 2 : 1);
            }
            bTwoHandSteering = bTwoHands;
            Steering = FMath::FInterpTo(Steering, FMath::Clamp(FMath::FindDeltaAngleDegrees(GripAngle, Angle), -105.0f, 105.0f), Step, 14.0f);
            bWheelHeld = true;
        }
        else
        {
            bWheelHeld = false;
            Steering = FMath::FInterpTo(Steering, 0.0f, Step, 6.0f);
        }

        if (bElectric)
        {
            if (!bSelectorHeld && !bWheelHeld && R.bTracked &&
                (bPinchAtSelector || (R.bGrip && ToSelector.SizeSquared() <= FMath::Square(12.0))))
            {
                bSelectorHeld = true;
                bSelectorPinchGrip = bPinchAtSelector;
                SelectorStartX = bSelectorPinchGrip ? PinchToSelector.Z : ToSelector.Z;
                ElectricSelectorTravel = 0.0f;
                UE_LOG(LogTemp, Display, TEXT("CarSpatial YU7 selector acquired pinch=%d"), bSelectorPinchGrip);
            }
            if (bSelectorHeld)
            {
                const FVector Position = bSelectorPinchGrip ? PinchToSelector : ToSelector;
                const bool bHolding = bSelectorPinchGrip ? R.bPinch : R.bGrip;
                if (!R.bTracked || (bHolding && (FMath::Abs(Position.Z) > 30.0 || FVector2D(Position.X, Position.Y).SizeSquared() > FMath::Square(20.0))))
                {
                    bSelectorHeld = false;
                    SelectorDetents = 0;
                }
                else if (!bHolding)
                {
                    if (SelectorDetents != 0 || bSelectorPinchGrip)
                    {
                        const ECarDriveGear Target = SelectorDetents < -1 ? ECarDriveGear::Drive
                            : (SelectorDetents > 1 ? ECarDriveGear::Reverse : (SelectorDetents ? ECarDriveGear::Neutral : ECarDriveGear::Park));
                        const bool bAccepted = Shift(Target, bEngineOn, L.bPinch);
                        UE_LOG(LogTemp, Display, TEXT("CarSpatial YU7 selector released gear=%d accepted=%d brake=%d travel_cm=%.1f"),
                            int32(Target), bAccepted, L.bPinch, ElectricSelectorTravel);
                    }
                    bSelectorHeld = false;
                    SelectorDetents = 0;
                }
                else
                {
                    const float Travel = Position.Z - SelectorStartX;
                    if (FMath::Abs(Travel) > FMath::Abs(ElectricSelectorTravel))
                    {
                        ElectricSelectorTravel = Travel;
                    }
                    const float Distance = FMath::Abs(ElectricSelectorTravel);
                    const int32 Stage = Distance >= 4.0f ? 2 : (Distance >= 1.8f ? 1 : 0);
                    SelectorDetents = ElectricSelectorTravel < 0.0f ? -Stage : Stage;
                }
            }
        }
    }

    const bool bGearPowered = Gear == ECarDriveGear::Drive || Gear == ECarDriveGear::Reverse;
    const bool bBrake = bParking || (Keyboard ? Keyboard->bBrake : ((bElectric || L.bGrip) && L.bPinch) || (bGearPowered && !bWheelHeld));
    const bool bThrottle = bEngineOn && bGearPowered && bWheelHeld && (Keyboard ? Keyboard->bThrottle : R.bPinch) && !bBrake;
    const float Direction = Gear == ECarDriveGear::Reverse ? -1.0f : 1.0f;
    const FVector RouteLocal = Showroom.InverseTransformPosition(Pose.GetLocation());
    const double BendX = FMath::Clamp(RouteLocal.X, -double(StraightHalfLength), double(StraightHalfLength));
    const double FromCenter = FVector2D(RouteLocal.X - BendX, RouteLocal.Y + BendRadius - LaneOffset).Size();
    const FCarDriveRoute* Route = DriveMap ? DriveMap->GetRoute() : nullptr;
    const FCarRoadProjection CurrentRoad = Route ? Route->Project(Pose.GetLocation()) : FCarRoadProjection{};
    const bool bOffRoad = Route ? CurrentRoad.Offset > CurrentRoad.HalfWidth : FMath::Abs(FromCenter - BendRadius) > 370.0;
    const float ModeTopCm = GetDriveModeTopSpeedKph() / 0.036f;
    float OpenRoadLimit = bElectric ? 1250.0f : FMath::Min(ModeTopCm, 60.0f / 0.036f);
    if (Route)
    {
        const bool bFinalApronApproach = CurrentRoad.Distance >= Route->Length() - 2700.0;
        OpenRoadLimit = bFinalApronApproach ? FMath::Min(ModeTopCm, 30.0f / 0.036f) : ModeTopCm;
    }
    const float Limit = Gear == ECarDriveGear::Reverse ? 330.0f : bOffRoad ? 480.0f : (bEasyDriving ? 700.0f : OpenRoadLimit);
    if (bThrottle && FMath::Abs(Speed) < Limit)
    {
        const float SpeedRatio = FMath::Clamp(FMath::Abs(Speed) / FMath::Max(1.0f, Limit), 0.0f, 1.0f);
        float Acceleration = 255.0f;
        if (bEasyDriving)
        {
            Acceleration = 200.0f;
        }
        else if (bElectric)
        {
            Acceleration = FMath::Lerp(335.0f, 230.0f, SpeedRatio);
        }
        else if (DriveMode == ECarDriveMode::Sport)
        {
            Acceleration = FMath::Lerp(540.0f, 340.0f, SpeedRatio);
        }
        else if (DriveMode == ECarDriveMode::Comfort)
        {
            Acceleration = FMath::Lerp(310.0f, 195.0f, SpeedRatio);
        }
        else
        {
            Acceleration = FMath::Lerp(430.0f, 260.0f, SpeedRatio);
        }
        Speed = FMath::FInterpConstantTo(Speed, Direction * Limit, Step, Acceleration);
    }
    else if (!bBrake && bThrottle)
    {
        Speed = FMath::FInterpConstantTo(Speed, Direction * Limit, Step, 210.0f);
    }
    else
    {
        Speed = FMath::FInterpConstantTo(Speed, 0.0f, Step, bBrake ? 800.0f : (bElectric ? 145.0f : 135.0f));
    }
    if (bParking && FMath::IsNearlyZero(Speed))
    {
        bParking = false;
        Shift(ECarDriveGear::Park, bEngineOn);
    }

    bBraking = bBrake && FMath::Abs(Speed) > 1.0f;
    UpdatePowertrain(Step, bEngineOn, bThrottle);
    float OncomingImpactKph = 0.0f;
    if (!bElectric && !bCrashActive && DriveMap && DriveMap->ConsumeOncomingImpact(OncomingImpactKph))
    {
        LastCrashSpeedKph = FMath::Max(GetSpeedExactKph() + OncomingImpactKph, OncomingImpactKph);
        bLastCrashSevere = LastCrashSpeedKph >= 20.0f;
        Speed = 0.0f;
        bCrashActive = true;
        bCrashJustTriggered = true;
        ++CollisionCount;
        bParking = false;
        bWheelHeld = false;
        bTwoHandSteering = false;
        bSelectorHeld = false;
        Gear = ECarDriveGear::Park;
        UE_LOG(LogTemp, Display, TEXT("CarSpatial oncoming impact triggered count=%d speed_kph=%.1f severe=%d"),
            CollisionCount, LastCrashSpeedKph, bLastCrashSevere);
    }
    if (bRouteActive && !bReachedRoadEnd && !bCrashActive && !IsParked())
    {
        DriveDurationSeconds += Step;
    }
    PeakSpeedKph = FMath::Max(PeakSpeedKph, GetSpeedKph());
    bool bRolled = false;
    if (!FMath::IsNearlyZero(Speed) && !bCrashActive)
    {
        const float MaxSteerDeg = FMath::GetMappedRangeValueClamped(FVector2f(30.0f, 110.0f), FVector2f(26.0f, 9.5f), GetSpeedExactKph());
        const float Turn = FMath::Tan(FMath::DegreesToRadians(Steering * (MaxSteerDeg / 105.0f))) * Speed / WheelbaseCm;
        const FVector Nose = -Pose.GetUnitAxis(EAxis::X).GetSafeNormal2D();
        const FVector Travel = Nose.RotateAngleAxis(FMath::RadiansToDegrees(Turn * Step * 0.5f), FVector::UpVector) * Speed * Step;
        FTransform Next = Pose;
        Next.SetRotation(FQuat(FVector::UpVector, Turn * Step) * Pose.GetRotation());
        Next.AddToTranslation(Travel + Pose.TransformVector(RearAxleLocal) - Next.TransformVector(RearAxleLocal));
        bool bCanMove = FVector::DistSquared2D(Next.GetLocation(), Showroom.GetLocation()) <= FMath::Square(9000.0);
        bool bTrafficBlocked = false;
        bool bTunnelWall = false;
        if (Route)
        {
            const FCarRoadProjection Surface = Route->Project(Next.GetLocation());
            bCanMove = Surface.Offset <= Surface.HalfWidth + 390.0;
            if (Route->IsTunnelAt(Surface.Distance, 170.0, 170.0))
            {
                const double ChassisCenter = Route->Project(Next.TransformPosition(FVector(117, 0, 0))).SignedOffset;
                const FVector RoadRight = RightOf(Surface.Tangent).GetSafeNormal();
                const double Extent = FMath::Abs(Next.GetUnitAxis(EAxis::X) | RoadRight) * 250.0 +
                    FMath::Abs(Next.GetUnitAxis(EAxis::Y) | RoadRight) * 112.0;
                const double Edge = FMath::Abs(ChassisCenter) + Extent;
                if (Edge > FCarDriveRoute::TunnelWallCm - 15.0)
                {
                    const double PreviousSide = FMath::Abs(Route->Project(Pose.TransformPosition(FVector(117, 0, 0))).SignedOffset);
                    bTunnelWall = FMath::Abs(ChassisCenter) >= PreviousSide - .05;
                }
            }
            if (!bReachedRoadEnd && Surface.Distance >= Route->Length() - 180.0 && Surface.Offset < Surface.HalfWidth)
            {
                bReachedRoadEnd = true;
                bRoadEndJustReached = true;
                UE_LOG(LogTemp, Display, TEXT("CarDriveMap arrival map=%d route_m=%.1f trip_m=%.1f duration_s=%.1f peak_kph=%d"),
                    static_cast<int32>(DriveMap->GetSelected()), (Route->Length() - FCarDriveRoute::StagingCm) / 100.0,
                    TripCm / 100.0, DriveDurationSeconds, PeakSpeedKph);
            }
            if (Surface.Distance >= Route->Length() - 0.1)
            {
                const auto& End = Route->Samples.Last();
                const double BeyondEnd = (Next.GetLocation() - End.Center) | End.Tangent.GetSafeNormal2D();
                if (BeyondEnd > 0.0)
                {
                    bCanMove = BeyondEnd <= FCarDriveRoute::ParkingApronCm - 280.0 &&
                        FMath::Abs(Surface.SignedOffset) <= End.HalfWidth - 150.0;
                }
            }
            if (bCanMove)
            {
                bTrafficBlocked = DriveMap->WouldHitTraffic(Pose, Next, Surface);
                FVector Position = Next.GetLocation();
                Position.Z = Surface.Height + FCarDriveRoute::BodyHeightCm;
                const FVector Forward = -Next.GetUnitAxis(EAxis::X).GetSafeNormal2D();
                const double Grade = Surface.Tangent.Z / Surface.Tangent.Size2D();
                const double Pitch = FVector::DotProduct(Forward, Surface.Tangent.GetSafeNormal2D()) * Grade;
                Next.SetLocation(Position);
                Next.SetRotation(FRotationMatrix::MakeFromXZ(-Forward - FVector::UpVector * Pitch, FVector::UpVector).ToQuat());
            }
        }
        if (bCanMove && !bTrafficBlocked && !bTunnelWall)
        {
            MoveCar(Next, GetOwner());
            TripCm += FMath::Abs(Speed) * Step;
            WheelRoll = FMath::UnwindRadians(WheelRoll - Speed * Step / TireRadiusCm);
            bRolled = true;
        }
        else
        {
            const float PreImpactSpeed = Speed;
            Speed = 0.0f;
            if (bTrafficBlocked)
            {
                LastCrashSpeedKph = DriveMap ? DriveMap->EstimateTrafficHitSpeedKph(Pose.GetLocation(), PreImpactSpeed)
                    : FMath::Abs(PreImpactSpeed) * 0.036f;
                bLastCrashSevere = LastCrashSpeedKph >= 20.0f;
                bCrashActive = true;
                bCrashJustTriggered = true;
                ++CollisionCount;
                bParking = false;
                bWheelHeld = false;
                bTwoHandSteering = false;
                bSelectorHeld = false;
                Gear = ECarDriveGear::Park;
                UE_LOG(LogTemp, Display, TEXT("CarSpatial traffic collision triggered count=%d speed_kph=%.1f severe=%d"),
                    CollisionCount, LastCrashSpeedKph, bLastCrashSevere);
            }
            else if (!bTunnelWall)
            {
                RequestPark();
            }
        }
    }
    const float PreviousSelectorAngle = AudiSelectorAngle;
    if (!bElectric)
    {
        const float TargetAngle = FMath::Clamp(5.0f * AudiLeverIndex(Gear) + AudiSelectorLean, 0.0f, 15.0f);
        AudiSelectorAngle = FMath::FInterpConstantTo(AudiSelectorAngle, TargetAngle, Step, 125.0f);
    }
    const bool bSteeringChanged = SteeringBefore != Steering;
    UpdateParts(bSteeringChanged, GearBefore != Gear || PreviousDetents != SelectorDetents || PreviousSelectorAngle != AudiSelectorAngle,
        bRolled || bSteeringChanged);
}

void UCarVRDrive::MoveCar(const FTransform& Destination, AActor* Rider)
{
    const FTransform RiderLocal = Rider ? Rider->GetActorTransform().GetRelativeTransform(Car->GetActorTransform()) : FTransform::Identity;
    Car->SetActorTransform(Destination, false, nullptr, ETeleportType::TeleportPhysics);
    if (Rider)
    {
        Rider->SetActorTransform(RiderLocal * Destination, false, nullptr, ETeleportType::TeleportPhysics);
    }
}

void UCarVRDrive::UpdateParts(bool bSteeringChanged, bool bSelectorChanged, bool bWheelsChanged)
{
    if (bSteeringChanged && Wheel.IsValid())
    {
        if (bElectric)
        {
            const FQuat Turn(WheelPlane(), FMath::DegreesToRadians(-Steering));
            FTransform Pose = ElectricWheelRest;
            Pose.SetLocation(ElectricWheelCenter + Turn.RotateVector(Pose.GetLocation() - ElectricWheelCenter));
            Pose.SetRotation(Turn * Pose.GetRotation());
            Wheel->SetWorldTransform(Pose * Car->GetActorTransform());
        }
        else
        {
            Wheel->SetRelativeRotation(WheelRest * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Steering)));
        }
    }
    if (bSelectorChanged && Selector.IsValid())
    {
        const FVector Pivot = bElectric ? ElectricSelectorCenter + FVector(0, 11, 0)
            : Showroom.InverseTransformPosition(FVector(0, -96.45, 59.25));
        const FQuat Tilt(bElectric ? FVector::ForwardVector : FVector::RightVector,
            FMath::DegreesToRadians(bElectric ? -7.0f * SelectorDetents : AudiSelectorAngle));
        FTransform Moved = SelectorRest;
        Moved.SetLocation(Pivot + Tilt.RotateVector(Moved.GetLocation() - Pivot));
        Moved.SetRotation(Tilt * Moved.GetRotation());
        Selector->SetWorldTransform(Moved * Car->GetActorTransform());
    }
    if (!bWheelsChanged)
    {
        return;
    }
    const FTransform CarTransform = Car->GetActorTransform();
    const FQuat Spin(FVector::RightVector, WheelRoll);
    const FQuat FrontTurn(FVector::UpVector, FMath::DegreesToRadians(Steering * (26.0f / 105.0f)));
    for (const FWheelVisual& Visual : Wheels)
    {
        if (auto* Part = Visual.Component.Get())
        {
            const FQuat Rotation = Visual.bFront ? FrontTurn * Spin : Spin;
            FTransform Pose = Visual.AtRest;
            Pose.SetLocation(Visual.Center + Rotation.RotateVector(Pose.GetLocation() - Visual.Center));
            Pose.SetRotation(Rotation * Pose.GetRotation());
            Part->SetWorldTransform(Pose * CarTransform);
        }
    }
}

TArray<FVector> UCarVRDrive::GetRouteCenterline(const FTransform& Origin)
{
    const FVector Start = Origin.GetLocation() - FVector(0, 0, 27.0);
    const FVector Nose = -Origin.GetUnitAxis(EAxis::X);
    const FVector Side = RightOf(Nose);
    TArray<FVector> Points;
    for (int32 End = 0; End < 2; ++End)
    {
        for (int32 Index = 0; Index <= 24; ++Index)
        {
            const double Angle = UE_PI * (End + Index / 24.0);
            Points.Add(Start + Nose * ((End == 0 ? StraightHalfLength : -StraightHalfLength) + BendRadius * FMath::Sin(Angle))
                + Side * (BendRadius - LaneOffset - BendRadius * FMath::Cos(Angle)));
        }
    }
    return Points;
}

void UCarVRDrive::PrepareRoute()
{
    if (Road.IsEmpty() && (!DriveMap || !DriveMap->GetRoute()))
    {
        CreateRoad();
    }
}

bool UCarVRDrive::CreateRoad()
{
#if !UE_BUILD_SHIPPING
    const double StartTime = FPlatformTime::Seconds();
#endif
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!Cube || !Base)
    {
        return false;
    }
    for (const FLinearColor& Color : {FLinearColor(0.065f, 0.072f, 0.081f), FLinearColor(0.78f, 0.8f, 0.78f), FLinearColor(0.93f, 0.61f, 0.08f)})
    {
        auto* Layer = NewObject<UInstancedStaticMeshComponent>(GetOwner());
        Layer->SetStaticMesh(Cube);
        Layer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Layer->SetCanEverAffectNavigation(false);
        Layer->SetCastShadow(false);
        Layer->SetVisibility(false);
        auto* Material = UMaterialInstanceDynamic::Create(Base, Layer);
        Material->SetVectorParameterValue(TEXT("Color"), Color);
        Layer->SetMaterial(0, Material);
        Road.Add(Layer);
    }

    const TArray<FVector> Points = GetRouteCenterline(Showroom);
    TArray<FTransform> Layers[3];
    Layers[0].Reserve(Points.Num());
    Layers[1].Reserve(Points.Num() * 2);
    Layers[2].Reserve(Points.Num() * 4);
    for (int32 Index = 0; Index < Points.Num(); ++Index)
    {
        const FVector A = Points[Index];
        const FVector B = Points[(Index + 1) % Points.Num()];
        const FVector Mid = (A + B) * 0.5;
        const FVector Across = RightOf((B - A).GetSafeNormal());
        const FQuat Rotation = (B - A).Rotation().Quaternion();
        const double Length = FVector::Dist(A, B);
        auto Add = [&](int32 Layer, FVector Center, double SegmentLength, double Width, double Height)
        {
            Layers[Layer].Emplace(Rotation, Center, FVector(SegmentLength, Width, Height) / 100.0);
        };
        Add(0, Mid, Length + 70.0, 730.0, 2.0);
        for (double Edge : {-340.0, 340.0})
        {
            Add(1, Mid + Across * Edge + FVector(0, 0, 1.25), Length + 46.0, 10.0, 0.35);
        }
        const int32 Dashes = FMath::Max(1, FMath::RoundToInt(Length / 190.0));
        for (int32 Dash = 0; Dash < Dashes; ++Dash)
        {
            Add(2, FMath::Lerp(A, B, (Dash + 0.5) / Dashes) + FVector(0, 0, 1.3), FMath::Min(85.0, Length * 0.6), 10.0, 0.4);
        }
    }
    for (int32 Layer = 0; Layer < UE_ARRAY_COUNT(Layers); ++Layer)
    {
        Road[Layer]->AddInstances(Layers[Layer], false, true, false);
        Road[Layer]->RegisterComponent();
    }
#if !UE_BUILD_SHIPPING
    UE_LOG(LogTemp, Display, TEXT("CarSpatial road batches surface=%d edge=%d lane=%d setup_ms=%.2f"),
        Layers[0].Num(), Layers[1].Num(), Layers[2].Num(), (FPlatformTime::Seconds() - StartTime) * 1000.0);
#endif
    return true;
}

void UCarVRDrive::ReturnToShowroom(AActor* Rider)
{
    if (!IsParked() || !HasRoute())
    {
        return;
    }
    ResetSession(Rider);
}

void UCarVRDrive::ResetSession(AActor* Rider)
{
    MoveCar(MapStart(), Rider);
    Gear = ECarDriveGear::Park;
    Speed = EngineRPM = Steering = WheelRoll = TripCm = GripAngle = 0.0f;
    ForwardRatio = 0;
    bParking = bBraking = bTwoHandSteering = false;
    bEasyDriving = bEasyInputArmed = bEasyHandEngaged = false;
    EasyHandCenterY = 0.0;
    AudiSelectorAngle = 0.0f;
    bWheelHeld = bSelectorHeld = false;
    bSelectorPinchGrip = false;
    ElectricSelectorTravel = SelectorStartX = 0.0f;
    SelectorDetents = 0;
    ResetAudiSelector();
    UpdateParts(true, true, true);
    for (UInstancedStaticMeshComponent* Layer : Road)
    {
        Layer->SetVisibility(false);
    }
    bRouteActive = false;
    bReachedRoadEnd = false;
    bRoadEndJustReached = false;
    bCrashActive = false;
    bCrashJustTriggered = false;
    bLastCrashSevere = false;
    LastCrashSpeedKph = 0.0f;
    bGearJustShifted = false;
    bHandNearSelector = false;
    DriveDurationSeconds = 0.0f;
    PeakSpeedKph = 0;
    CollisionCount = 0;
}

void UCarVRDrive::AlignAtMapStart()
{
    check(IsParked() && !HasRoute());
    bReachedRoadEnd = false;
    bRoadEndJustReached = false;
    bCrashActive = false;
    bCrashJustTriggered = false;
    DriveDurationSeconds = 0.0f;
    PeakSpeedKph = 0;
    CollisionCount = 0;
    MoveCar(MapStart(), nullptr);
}

FTransform UCarVRDrive::MapStart() const
{
    FTransform Start = Showroom;
    if (const FCarDriveRoute* Route = DriveMap ? DriveMap->GetRoute() : nullptr)
    {
        FVector Position = Start.GetLocation();
        Position.Z = Route->Project(Position).Height + FCarDriveRoute::BodyHeightCm;
        Start.SetLocation(Position);
    }
    return Start;
}

#undef LOCTEXT_NAMESPACE

#if !UE_BUILD_SHIPPING
void UCarVRDrive::ReadBenchmarkHands(const TArray<FVector>& Route, FXRHandTrackingState& Left, FXRHandTrackingState& Right) const
{
    const FTransform Pose = Car->GetActorTransform();
    const FVector Location = Pose.GetLocation();
    FVector Closest;
    if (const auto* OpenRoute = DriveMap ? DriveMap->GetRoute() : nullptr)
    {
        const auto& End = OpenRoute->Samples.Last();
        const FVector FinalHeading = End.Tangent.GetSafeNormal2D();
        const auto Station = OpenRoute->Project(Location);
        const double BeyondEnd = Station.Distance >= OpenRoute->Length() - .1 ? FMath::Max(0.0, (Location - End.Center) | FinalHeading) : 0.0;
        const double Target = Station.Distance + BeyondEnd + 720.0;
        const auto Ahead = OpenRoute->Sample(Target);
        Closest = Ahead.Center + RightOf(Ahead.Tangent).GetSafeNormal() * FCarDriveRoute::PlayerLaneCm;
        Closest += FinalHeading * FMath::Max(0.0, Target - OpenRoute->Length());
    }
    else
    {
        double Nearest = TNumericLimits<double>::Max();
        int32 Segment = 0;
        for (int32 Index = 0; Index < Route.Num(); ++Index)
        {
            const FVector Point = FMath::ClosestPointOnSegment(Location, Route[Index], Route[(Index + 1) % Route.Num()]);
            const double Distance = FVector::DistSquared2D(Location, Point);
            if (Distance < Nearest)
            {
                Nearest = Distance;
                Segment = Index;
                Closest = Point;
            }
        }
        double Remaining = 720.0;
        for (int32 Count = 0; Count < Route.Num(); ++Count)
        {
            Segment = (Segment + 1) % Route.Num();
            const double Length = FVector::Dist(Closest, Route[Segment]);
            if (Length >= Remaining)
            {
                Closest = FMath::Lerp(Closest, Route[Segment], Remaining / Length);
                break;
            }
            Closest = Route[Segment];
            Remaining -= Length;
        }
    }
    const FVector Aim = Closest - Location;
    const double Lateral = FVector::DotProduct(Aim, RightOf(-Pose.GetUnitAxis(EAxis::X)));
    const double Angle = bWheelHeld ? FMath::DegreesToRadians(GripAngle) +
        FMath::Atan2(2.0 * WheelbaseCm * Lateral, Aim.SizeSquared2D()) * (105.0 / 26.0) : 0.0;
    const FVector Up = FVector::VectorPlaneProject(FVector::UpVector, FVector(0.949, 0, 0.315).GetSafeNormal()).GetSafeNormal();
    const FVector Span = 17.0 * (-FVector::RightVector * FMath::Cos(Angle) - Up * FMath::Sin(Angle));
    const auto SetHand = [&](FXRHandTrackingState& Hand, const FVector& Local, bool bPinch)
    {
        const FVector Palm = Pose.TransformPosition(Local);
        Hand.bValid = true;
        Hand.TrackingStatus = ETrackingStatus::Tracked;
        Hand.HandKeyLocations.Init(Palm, EHandKeypointCount);
        Hand.HandKeyLocations[int32(EHandKeypoint::MiddleTip)] += FVector(0.0, 0.0, 5.0);
        Hand.HandKeyLocations[int32(EHandKeypoint::ThumbTip)] += FVector(0.0, bPinch ? 1.0 : 7.0, 0.0);
    };
    SetHand(Left, WheelCenter() - Span, false);
    SetHand(Right, WheelCenter() + Span, true);
}

bool UCarVRDrive::Validate(bool bEngineOn, TFunctionRef<void()> Observe)
{
    constexpr float Dt = 1.0f / 60.0f;
    const auto HandAt = [&](FVector Local, bool bClosed, bool bPinched)
    {
        FXRHandTrackingState State;
        State.bValid = true;
        State.TrackingStatus = ETrackingStatus::Tracked;
        const FVector Palm = Car->GetActorTransform().TransformPosition(Local);
        State.HandKeyLocations.Init(Palm, EHandKeypointCount);
        State.HandKeyLocations[int32(EHandKeypoint::MiddleTip)] += FVector(0, 0, bClosed ? 5.0 : 14.0);
        State.HandKeyLocations[int32(EHandKeypoint::ThumbTip)] += FVector(0, bPinched ? 1.0 : 7.0, 0);
        return State;
    };
    const auto AudiPinchAt = [&](const FVector& Local, double Opening = 1.0)
    {
        auto Hand = HandAt(Local, false, true);
        const double Units = GetWorld()->GetWorldSettings()->WorldToMeters / 100.0;
        Hand.HandKeyLocations[int32(EHandKeypoint::ThumbTip)] = Hand.HandKeyLocations[int32(EHandKeypoint::IndexTip)] +
            Car->GetActorQuat().RotateVector(FVector(0, Opening * Units, 0));
        Update(Dt, bEngineOn, {}, Hand);
    };
    const auto PullSelector = [&](double Offset)
    {
        const FVector Start = SelectorCenter();
        if (bElectric && Offset > 0.0)
        {
            // The fingertips can reach the stalk while the palm stays well outside its grab zone.
            const auto PinchAt = [&](double Down, bool bPinching)
            {
                auto Hand = HandAt(Start - FVector(0, 0, Down), false, bPinching);
                Hand.HandKeyLocations[int32(EHandKeypoint::Palm)] += Car->GetActorTransform().TransformVectorNoScale(FVector(19, 0, 0));
                return Hand;
            };
            const auto Brake = HandAt(WheelCenter(), false, true);
            Update(Dt, bEngineOn, Brake, PinchAt(0.0, true));
            Update(Dt, bEngineOn, Brake, PinchAt(5.0, true));
            Update(Dt, bEngineOn, Brake, PinchAt(2.0, true));
            Update(Dt, bEngineOn, Brake, PinchAt(1.0, false));
            return;
        }
        Update(Dt, bEngineOn, {}, HandAt(Start, true, false));
        const FVector End = Start + (bElectric ? FVector(0, 0, -Offset) : FVector(Offset, 0, 0));
        const FXRHandTrackingState Brake = bElectric ? HandAt(WheelCenter(), false, true) : FXRHandTrackingState{};
        Update(Dt, bEngineOn, Brake, HandAt(End, true, false));
        Update(Dt, bEngineOn, Brake, HandAt(End, false, false));
    };
    const auto Grip = [&](int32 Frames, float Degrees, bool bAccelerate, bool bBrake)
    {
        const FVector Up = FVector::VectorPlaneProject(FVector::UpVector, WheelPlane()).GetSafeNormal();
        const FVector Side = -FVector::RightVector;
        const double Angle = FMath::DegreesToRadians(Degrees);
        const FVector Span = 17.0 * (Side * FMath::Cos(Angle) - Up * FMath::Sin(Angle));
        for (int32 Frame = 0; Frame < Frames; ++Frame)
        {
            Update(Dt, bEngineOn, HandAt(WheelCenter() - Span, true, bBrake), HandAt(WheelCenter() + Span, true, bAccelerate));
        }
    };

    const auto RightOnly = [&](int32 Frames, bool bPinch)
    {
        for (int32 Frame = 0; Frame < Frames; ++Frame)
        {
            Update(Dt, bEngineOn, {}, HandAt(WheelCenter() - FVector::RightVector * 17.0, false, bPinch));
        }
    };

    const bool bNoPower = !Shift(ECarDriveGear::Drive, false, true) && IsParked();
    const bool bBrakeRequired = !bElectric || !Shift(ECarDriveGear::Drive, true);
    for (int32 Frame = 0; Frame < 60; ++Frame)
    {
        Update(Dt, bEngineOn, {}, {});
    }
    Observe();
    bool bSideMotionIgnored = true;
    bool bShortDropoutRecovered = true;
    bool bLongDropoutCanceled = true;
    bool bMultiDetent = true;
    if (bElectric)
    {
        PullSelector(13.0);
    }
    else
    {
        const FVector Start = SelectorCenter();
        AudiPinchAt(Start);
        for (int32 Frame = 0; Frame < 25; ++Frame)
        {
            Update(Dt, bEngineOn, {}, {});
        }
        AudiPinchAt(Start + FVector(3.2, 0, 0));
        bLongDropoutCanceled = IsParked() && !IsHoldingSelector();
        AudiPinchAt(Start, 6.0);

        // The fingers are at the outer edge of the grab zone and move mostly sideways first, then pull smoothly P->R->N->D.
        const FVector OuterGrip = Start + FVector(0, 12.6, 0);
        AudiPinchAt(OuterGrip);
        AudiPinchAt(OuterGrip + FVector(1.0, 0, 7.5));
        bSideMotionIgnored = IsParked() && IsHoldingSelector();
        AudiPinchAt(OuterGrip + FVector(1.4, 0, 1.6));
        Update(Dt, bEngineOn, {}, {});
        Update(Dt, bEngineOn, {}, {});
        AudiPinchAt(OuterGrip + FVector(2.8, 0, 1.6), 3.4);
        bShortDropoutRecovered = Gear == ECarDriveGear::Reverse && IsHoldingSelector();
        AudiPinchAt(OuterGrip + FVector(5.6, 0, 1.6), 3.4);
        const bool bReachedNeutral = Gear == ECarDriveGear::Neutral;
        AudiPinchAt(OuterGrip + FVector(8.4, 0, 1.6), 3.4);
        bMultiDetent = bReachedNeutral && Gear == ECarDriveGear::Drive;
        AudiPinchAt(OuterGrip, 6.0);
    }
    const bool bPhysicalShift = Gear == ECarDriveGear::Drive;
    const bool bRoad = Road.Num() == 3 && Road[0]->GetInstanceCount() >= 50;
    const FTransform CarStart = Car->GetActorTransform();
    const FTransform Seat = GetOwner()->GetActorTransform().GetRelativeTransform(CarStart);
    if (bElectric)
    {
        Grip(120, 0.0f, true, false);
    }
    else
    {
        RightOnly(120, true);
    }
    const double ForwardCm = FVector::DotProduct(Car->GetActorLocation() - CarStart.GetLocation(), -CarStart.GetUnitAxis(EAxis::X));
    const bool bForward = bWheelHeld && Speed > 350.0f && ForwardCm > 350.0;
    const bool bInterlock = bBrakeRequired && !Shift(ECarDriveGear::Reverse, bEngineOn, true) && !Shift(ECarDriveGear::Park, bEngineOn);
    bool bCoast = true;
    if (!bElectric)
    {
        const float BeforeRelease = Speed;
        RightOnly(16, false);
        bCoast = bWheelHeld && Speed > 0.0f && Speed < BeforeRelease;
        RightOnly(22, true);
        Grip(2, 0.0f, true, false);
    }
    Grip(90, 42.0f, true, false);
    const double Heading = FMath::FindDeltaAngleDegrees(CarStart.Rotator().Yaw, Car->GetActorRotation().Yaw);
    const bool bTurn = Heading > 12.0 && Steering > 30.0f;
    const bool bClockwise = bElectric || (Wheel.IsValid() &&
        (WheelRest.Inverse() * Wheel->GetRelativeRotation().Quaternion()).X > 0.1);
    const bool bVisual = !bElectric || (IsRigReady()
        && !Wheel->GetComponentTransform().GetRelativeTransform(Car->GetActorTransform()).GetRotation().Equals(ElectricWheelRest.GetRotation(), 0.02)
        && !Wheels[0].Component->GetComponentTransform().GetRelativeTransform(Car->GetActorTransform()).GetRotation().Equals(Wheels[0].AtRest.GetRotation(), 0.02));
    const bool bSeat = GetOwner()->GetActorTransform().GetRelativeTransform(Car->GetActorTransform()).Equals(Seat, 0.01);
    const int32 PeakKph = GetSpeedKph();
    Observe();
    bool bMotionBlockedWithHint = true;
    bool bNoDeferredShift = true;
    if (!bElectric)
    {
        const FVector Start = SelectorCenter();
        const FVector HeldNeutral = Start - FVector(2.8, 0.4, 0.8);
        const FVector HeldReverse = Start - FVector(5.8, 0.4, 0.8);
        AudiPinchAt(Start);
        AudiPinchAt(HeldNeutral);
        AudiPinchAt(HeldReverse);
        bMotionBlockedWithHint = Gear == ECarDriveGear::Neutral && !AudiSelectorHint.IsEmpty() &&
            FMath::Abs(Speed) > ShiftStopSpeed;
        for (int32 Frame = 0; Frame < 400; ++Frame)
        {
            AudiPinchAt(HeldReverse);
        }
        bNoDeferredShift = Gear == ECarDriveGear::Neutral && FMath::IsNearlyZero(Speed) && AudiSelectorHint.IsEmpty();
        AudiPinchAt(HeldReverse, 6.0);
        Shift(ECarDriveGear::Drive, bEngineOn);
    }
    Grip(150, 0.0f, true, true);
    const bool bBrake = FMath::IsNearlyZero(Speed);
    Observe();
    Update(Dt, bEngineOn, {}, {});
    if (bElectric)
    {
        PullSelector(-9.0);
    }
    else
    {
        PullSelector(-3.0);
        PullSelector(-3.0);
    }
    Grip(70, 0.0f, true, false);
    const bool bReverse = Gear == ECarDriveGear::Reverse && Speed < -150.0f;
    Observe();
    for (int32 Frame = 0; Frame < 70; ++Frame)
    {
        Update(Dt, bEngineOn, {}, {});
    }
    const bool bTrackingLoss = FMath::IsNearlyZero(Speed);
    bool bPushBack = true;
    if (!bElectric)
    {
        PullSelector(-3.0);
        bPushBack = IsParked();
    }
    const bool bNeutral = Shift(ECarDriveGear::Neutral, bEngineOn);
    Grip(45, 0.0f, true, false);
    const bool bNoDriveInNeutral = bNeutral && FMath::IsNearlyZero(Speed);
    if (bElectric)
    {
        Update(Dt, bEngineOn, {}, HandAt(SelectorCenter(), false, true));
        Update(Dt, bEngineOn, {}, HandAt(SelectorCenter(), false, false));
    }
    else
    {
        RequestPark();
        Update(Dt, bEngineOn, {}, {});
    }
    const bool bPark = IsParked();
    Observe();
    ReturnToShowroom(GetOwner());
    const bool bReturn = !HasRoute() && Car->GetActorTransform().Equals(Showroom, 0.01);
    UE_LOG(LogTemp, Display, TEXT("CarSpatial drive check start=%d no_power=%d physical_shift=%d road=%d forward=%d turn=%d seat=%d interlock=%d brake=%d reverse=%d tracking_loss=%d neutral=%d park=%d return=%d forward_cm=%.1f yaw_deg=%.1f peak_kph=%d"),
        bEngineOn, bNoPower, bPhysicalShift, bRoad, bForward, bTurn, bSeat, bInterlock, bBrake, bReverse, bTrackingLoss,
        bNoDriveInNeutral, bPark, bReturn, ForwardCm, Heading, PeakKph);
    if (bElectric)
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial YU7 drive visuals=%d brake_required=%d"), bVisual, bBrakeRequired);
    }
    else
    {
        UE_LOG(LogTemp, Display, TEXT("CarSpatial Audi drive right_only=%d coast=%d clockwise=%d pull_reverse=%d push_back=%d"),
            bForward, bCoast, bClockwise, bReverse, bPushBack);
        UE_LOG(LogTemp, Display, TEXT("CarSpatial Audi selector validation side_ignored=%d short_dropout=%d long_dropout=%d multi_detent=%d moving_blocked=%d no_deferred=%d"),
            bSideMotionIgnored, bShortDropoutRecovered, bLongDropoutCanceled, bMultiDetent, bMotionBlockedWithHint, bNoDeferredShift);
    }
    return bEngineOn && bNoPower && bPhysicalShift && bRoad && bForward && bTurn && bSeat && bInterlock && bBrake && bReverse
        && bTrackingLoss && bNoDriveInNeutral && bPark && bReturn && bVisual && bCoast && bClockwise && bPushBack;
}

bool UCarVRDrive::ValidateEasyDrive()
{
    constexpr float Step = 1.0f / 60.0f;
    const auto Hand = [&](double Lateral, bool bPinching, int32 Frames, bool bAllowInput = true)
    {
        for (int32 Frame = 0; Frame < Frames; ++Frame)
        {
            FXRHandTrackingState Right;
            Right.bValid = true;
            Right.TrackingStatus = ETrackingStatus::Tracked;
            const FVector Palm = Car->GetActorTransform().TransformPosition(WheelCenter() + FVector(20, Lateral, 10));
            Right.HandKeyLocations.Init(Palm, EHandKeypointCount);
            Right.HandKeyLocations[int32(EHandKeypoint::MiddleTip)] += FVector(0, 0, 15);
            Right.HandKeyLocations[int32(EHandKeypoint::ThumbTip)] += FVector(0, bPinching ? 1 : 7, 0);
            Update(Step, true, {}, Right, bAllowInput);
        }
    };
    const bool bStarted = bEasyDriving && Gear == ECarDriveGear::Drive && HasRoute();
    Hand(0, true, 15);
    const bool bNoClickAcceleration = FMath::IsNearlyZero(Speed);
    Hand(0, false, 1);
    Hand(0, true, 80);
    const bool bForward = Speed > 220.0f;
    const double Heading = Car->GetActorRotation().Yaw;
    Hand(-15, true, 70);
    const bool bTurn = Steering > 35.0f && FMath::FindDeltaAngleDegrees(Heading, Car->GetActorRotation().Yaw) > 5.0;
    Hand(-15, false, 100);
    const bool bReleaseStops = FMath::IsNearlyZero(Speed);
    Hand(0, true, 60, false);
    const bool bMenuBlocks = FMath::IsNearlyZero(Speed);
    Hand(0, false, 1);
    Hand(0, true, 80);
    const bool bResumes = Speed > 220.0f;
    for (int32 Frame = 0; Frame < 100; ++Frame)
    {
        Update(Step, true, {}, {});
    }
    Hand(0, true, 10);
    const bool bLossStops = FMath::IsNearlyZero(Speed);
    RequestPark();
    Update(Step, true, {}, {});
    const bool bPark = IsParked() && !bEasyDriving;
    const double Distance = GetTripKm() * 1000.0;
    ReturnToShowroom(GetOwner());
    UE_LOG(LogTemp, Display, TEXT("CarSpatial YU7 easy check started=%d click_safe=%d forward=%d turn=%d release_stop=%d menu_block=%d resumes=%d tracking_stop=%d park=%d trip_m=%.1f"),
        bStarted, bNoClickAcceleration, bForward, bTurn, bReleaseStops, bMenuBlocks, bResumes, bLossStops, bPark, Distance);
    return bStarted && bNoClickAcceleration && bForward && bTurn && bReleaseStops && bMenuBlocks && bResumes && bLossStops && bPark;
}
#endif
