#include "CarExplodedView.h"

#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/Actor.h"

#define LOCTEXT_NAMESPACE "CarExplodedView"

namespace
{
enum EGroup
{
    Front, LeftDoor, RightDoor, Glass, Roof, Rear, Dashboard, Seats,
    FrontLeft, FrontRight, RearLeft, RearRight
};
enum EWheelPart { Tire, Rim, Rotor, Caliper };
struct FAssembly
{
    FText Title;
    FText Description;
    FName Icon;
    FVector Travel;
};

const FAssembly Assemblies[] = {
    {LOCTEXT("Front", "前围"), LOCTEXT("FrontDesc", "发动机盖、格栅和前灯组"), TEXT("GlyphCar"), {-137, 0, 38}},
    {LOCTEXT("LeftDoor", "左车门"), LOCTEXT("DoorDesc", "外门板、玻璃、饰板和后视镜"), TEXT("GlyphDoor"), {0, 144, 30}},
    {LOCTEXT("RightDoor", "右车门"), LOCTEXT("DoorDesc", "外门板、玻璃、饰板和后视镜"), TEXT("GlyphDoor"), {0, -144, 30}},
    {LOCTEXT("Glass", "前挡玻璃"), LOCTEXT("GlassDesc", "前挡、密封饰条和雨刷"), TEXT("GlyphWindow"), {-42, 0, 133}},
    {LOCTEXT("Roof", "敞篷车顶"), LOCTEXT("RoofDesc", "软顶总成和外侧饰条"), TEXT("GlyphRoof"), {25, 0, 215}},
    {LOCTEXT("Rear", "后围"), LOCTEXT("RearDesc", "后备厢盖、尾灯和排气尾管"), TEXT("GlyphTrunk"), {143, 0, 39}},
    {LOCTEXT("Dashboard", "仪表中控"), LOCTEXT("DashDesc", "方向盘、仪表和中控台"), TEXT("GlyphTrim"), {-25, 0, 76}},
    {LOCTEXT("Seats", "座椅"), LOCTEXT("SeatsDesc", "前排座椅、后排座垫和靠背"), TEXT("GlyphSeat"), {70, 0, 121}},
    {LOCTEXT("FrontLeft", "左前轮"), LOCTEXT("WheelDesc", "轮胎、轮毂、制动盘和卡钳"), TEXT("GlyphWheel"), {-43, 151, 14}},
    {LOCTEXT("FrontRight", "右前轮"), LOCTEXT("WheelDesc", "轮胎、轮毂、制动盘和卡钳"), TEXT("GlyphWheel"), {-43, -151, 14}},
    {LOCTEXT("RearLeft", "左后轮"), LOCTEXT("WheelDesc", "轮胎、轮毂、制动盘和卡钳"), TEXT("GlyphWheel"), {62, 151, 14}},
    {LOCTEXT("RearRight", "右后轮"), LOCTEXT("WheelDesc", "轮胎、轮毂、制动盘和卡钳"), TEXT("GlyphWheel"), {62, -151, 14}}
};

const FText WheelLabels[] = {
    LOCTEXT("Tire", "轮胎"), LOCTEXT("Rim", "轮毂"), LOCTEXT("Rotor", "制动盘"), LOCTEXT("Caliper", "制动卡钳")
};
const FText WheelDescriptions[] = {
    LOCTEXT("TireDesc", "橡胶胎面与胎侧，包覆轮毂并接触路面。"),
    LOCTEXT("RimDesc", "金属轮毂支撑轮胎，并与轮毂轴承及制动组件相连。"),
    LOCTEXT("RotorDesc", "制动盘随车轮旋转，盘面与刹车片接触产生制动力。"),
    LOCTEXT("CaliperDesc", "卡钳夹紧制动盘两侧的刹车片。")
};

bool ContainsAny(const FString& Name, std::initializer_list<const TCHAR*> Tokens)
{
    for (const TCHAR* Token : Tokens)
    {
        if (Name.Contains(Token))
        {
            return true;
        }
    }
    return false;
}

int32 Classify(const FString& Name, int32& WheelPart)
{
    if (Name.StartsWith(TEXT("sm_tire"))) { WheelPart = Tire; }
    else if (Name.StartsWith(TEXT("sm_rim"))) { WheelPart = Rim; }
    else if (Name.StartsWith(TEXT("sm_brakerotor"))) { WheelPart = Rotor; }
    else if (Name.StartsWith(TEXT("sm_brakecaliper"))) { WheelPart = Caliper; }
    if (WheelPart != INDEX_NONE)
    {
        const bool bRear = Name.Contains(TEXT("rear"));
        const bool bLeft = Name.Contains(TEXT("left"));
        return bRear ? (bLeft ? RearLeft : RearRight) : (bLeft ? FrontLeft : FrontRight);
    }
    if (ContainsAny(Name, {TEXT("door"), TEXT("mirrorbody"), TEXT("mirrorleft"), TEXT("mirrorright"), TEXT("speakergrill")}))
    {
        if (Name.Contains(TEXT("left"))) { return LeftDoor; }
        if (Name.Contains(TEXT("right"))) { return RightDoor; }
    }
    if (ContainsAny(Name, {TEXT("windshield"), TEXT("winshield"), TEXT("wshield"), TEXT("sunvisor"), TEXT("rvmirrormount"), TEXT("rearviewmirror"), TEXT("wiperrecess")}))
    {
        return Glass;
    }
    if (ContainsAny(Name, {TEXT("convertible"), TEXT("topweatherstripping")})) { return Roof; }
    if (ContainsAny(Name, {TEXT("trunk"), TEXT("exhaust"), TEXT("rearlights"), TEXT("brakelight"), TEXT("brakeinner"),
        TEXT("brakeouter"), TEXT("reflectorlowerrear"), TEXT("brakemain"), TEXT("brakereflector"), TEXT("brakeindicator")}))
    {
        return Rear;
    }
    if (ContainsAny(Name, {TEXT("hood"), TEXT("headlight"), TEXT("frontgrill"), TEXT("lightgrill"), TEXT("airdam"), TEXT("amberlens")}))
    {
        return Front;
    }
    if (ContainsAny(Name, {TEXT("seatfront"), TEXT("seatrear"), TEXT("seatbelts")})) { return Seats; }
    if (ContainsAny(Name, {TEXT("dash"), TEXT("gauge"), TEXT("infoscreen"), TEXT("infobezel"), TEXT("steeringwheel"), TEXT("shifter"),
        TEXT("centerconsole"), TEXT("dialback"), TEXT("speedneedle"), TEXT("tachneedle"), TEXT("glovebox"), TEXT("heating")}))
    {
        return Dashboard;
    }
    return INDEX_NONE;
}

FText DetailName(const FString& Name)
{
    if (Name.Contains(TEXT("hood"))) { return LOCTEXT("HoodDetail", "发动机盖"); }
    if (Name.Contains(TEXT("frontgrill"))) { return LOCTEXT("GrilleDetail", "前格栅"); }
    if (Name.Contains(TEXT("headlight"))) { return LOCTEXT("LampDetail", "前灯组件"); }
    if (Name.Contains(TEXT("doorglass"))) { return LOCTEXT("DoorGlassDetail", "侧窗玻璃"); }
    if (Name.Contains(TEXT("doormain"))) { return LOCTEXT("DoorSkinDetail", "车门外板"); }
    if (ContainsAny(Name, {TEXT("doorinterior"), TEXT("doorpanelint"), TEXT("doortrim")})) { return LOCTEXT("DoorTrimDetail", "车门饰板"); }
    if (Name.Contains(TEXT("trunkmain"))) { return LOCTEXT("LidDetail", "后备厢盖"); }
    if (Name.Contains(TEXT("steeringwheel"))) { return LOCTEXT("SteeringDetail", "方向盘"); }
    if (Name.Contains(TEXT("infoscreen"))) { return LOCTEXT("ScreenDetail", "中控屏"); }
    if (ContainsAny(Name, {TEXT("seatfrontleftback"), TEXT("seatfrontrightback")})) { return LOCTEXT("SeatBackDetail", "座椅靠背"); }
    return FText::GetEmpty();
}
}

bool UCarExplodedView::Open(AActor& Vehicle)
{
    Close();
    AActor* Actor = Vehicle.GetWorld()->SpawnActor<AActor>();
    if (!Actor)
    {
        return false;
    }
    Actor->SetActorHiddenInGame(true);
    auto* Root = NewObject<USceneComponent>(Actor, TEXT("ExplodedAudiRoot"));
    Actor->SetRootComponent(Root);
    Root->RegisterComponent();
    // Keep the parts in vehicle space when switching scenery or changing the MR pose.
    if (!Actor->AttachToActor(&Vehicle, FAttachmentTransformRules::SnapToTargetIncludingScale))
    {
        Actor->Destroy();
        return false;
    }
    if (auto* Overlay = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/CarConfigurator/VRCabin/M_ExplodedSelection.M_ExplodedSelection")))
    {
        SelectionMaterial = UMaterialInstanceDynamic::Create(Overlay, this);
    }
    CopyParts(Vehicle, *Actor);
    if (Parts.IsEmpty())
    {
        Actor->Destroy();
        return false;
    }
    Preview = Actor;
    Source = &Vehicle;
    bSourceWasHidden = Vehicle.IsHidden();
    Vehicle.SetActorHiddenInGame(true);
    Actor->SetActorHiddenInGame(false);
    SetStage(1);
    return true;
}

void UCarExplodedView::CopyParts(AActor& Vehicle, AActor& Actor)
{
    const FTransform RootPose = Vehicle.GetActorTransform();
    for (UMeshComponent* Original : TInlineComponentArray<UMeshComponent*>(&Vehicle))
    {
        if (!Original->IsVisible() || Original->bHiddenInGame)
        {
            continue;
        }
        auto* Static = Cast<UStaticMeshComponent>(Original);
        auto* Skeletal = Cast<USkeletalMeshComponent>(Original);
        UStaticMesh* StaticAsset = Static ? Static->GetStaticMesh() : nullptr;
        USkeletalMesh* SkeletalAsset = Skeletal ? Skeletal->GetSkeletalMeshAsset() : nullptr;
        const UObject* Asset = StaticAsset ? static_cast<UObject*>(StaticAsset) : SkeletalAsset;
        if (!Asset || !Asset->GetPathName().StartsWith(TEXT("/Game/CarConfigurator/")))
        {
            continue;
        }
        const FString Name = Asset->GetName().ToLower();
        int32 WheelPart = INDEX_NONE;
        const int32 Group = Classify(Name, WheelPart);
        UMeshComponent* Mesh;
        FBox Bounds(ForceInit);
        if (StaticAsset)
        {
            auto* Copy = NewObject<UStaticMeshComponent>(&Actor);
            Copy->SetStaticMesh(StaticAsset);
            Copy->SetForcedLodModel(Static->ForcedLodModel);
            Mesh = Copy;
            Bounds = StaticAsset->GetBoundingBox();
        }
        else
        {
            auto* Copy = NewObject<UPoseableMeshComponent>(&Actor);
            Copy->SetSkinnedAssetAndUpdate(SkeletalAsset);
            Mesh = Copy;
            Bounds = SkeletalAsset->GetBounds().GetBox();
        }
        Mesh->SetupAttachment(Actor.GetRootComponent());
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCastShadow(Original->CastShadow);
        for (int32 Index = 0; Index < Original->GetNumMaterials(); ++Index)
        {
            Mesh->SetMaterial(Index, Original->GetMaterial(Index));
        }
        const FTransform Home = Original->GetComponentTransform().GetRelativeTransform(RootPose);
        Mesh->SetRelativeTransform(Home);
        Mesh->RegisterComponent();
        if (auto* Pose = Cast<UPoseableMeshComponent>(Mesh))
        {
            Pose->CopyPoseFromSkeletalComponent(Skeletal);
        }
        auto& Part = Parts.AddDefaulted_GetRef();
        Part.Original = Original;
        Part.Mesh = Mesh;
        Part.Home = Home;
        Part.LocalBounds = Bounds;
        Part.Group = Group;
        Part.WheelPart = WheelPart;
        if (Group != INDEX_NONE && WheelPart == INDEX_NONE)
        {
            Part.DetailLabel = DetailName(Name);
        }
        if (WheelPart != INDEX_NONE)
        {
            const double Side = FMath::Sign(Assemblies[Group].Travel.Y);
            const double Travel[] = {108.0, 65.0, 27.0, 0.0};
            Part.DetailOffset = FVector(0, Travel[WheelPart] * Side, WheelPart == Caliper ? 30.0 : 0.0);
        }
        else if (Group == Front && Name.Contains(TEXT("hood")))
        {
            Part.DetailOffset = FVector(12, 0, 60);
        }
        else if (Group == LeftDoor || Group == RightDoor)
        {
            const double Side = FMath::Sign(Assemblies[Group].Travel.Y);
            if (Name.Contains(TEXT("doorglass"))) { Part.DetailOffset = FVector(0, 0, 65); }
            else if (ContainsAny(Name, {TEXT("doorinterior"), TEXT("doorpanelint"), TEXT("doortrim")})) { Part.DetailOffset = FVector(28, 42 * Side, 12); }
        }
    }
}

void UCarExplodedView::SetModelVisible(bool bVisible)
{
    EndDrag();
    const bool bShowParts = bVisible && (Stage != 0 || bReturning);
    Preview->SetActorHiddenInGame(!bShowParts);
    if (bVisible) { Source->SetActorHiddenInGame(bShowParts || bSourceWasHidden); }
}

void UCarExplodedView::RefreshAppearance()
{
    // Variants may replace whole meshes as well as materials. Match placement by source component.
    EndDrag();
    const auto Chosen = Parts.IsValidIndex(SelectedPart) ? Parts[SelectedPart].Original : nullptr;
    TArray<FPart> Previous = MoveTemp(Parts);
    CopyParts(*Source.Get(), *Preview.Get());
    if (Parts.IsEmpty())
    {
        Parts = MoveTemp(Previous);
        return;
    }
    TMap<TWeakObjectPtr<UMeshComponent>, const FPart*> BySource;
    for (const FPart& Old : Previous)
    {
        BySource.Add(Old.Original, &Old);
        if (auto* Mesh = Old.Mesh.Get()) { Mesh->DestroyComponent(); }
    }
    SelectedPart = INDEX_NONE;
    for (int32 Index = 0; Index < Parts.Num(); ++Index)
    {
        FPart& Part = Parts[Index];
        if (const FPart* const* Old = BySource.Find(Part.Original))
        {
            Part.ManualOffset = (*Old)->ManualOffset;
            Part.ReturnStart = (*Old)->ReturnStart;
        }
        else { Part.ReturnStart = Part.Home.GetLocation(); }
        if (Part.Original == Chosen) { SelectedPart = Index; }
    }
    UpdateVisibility();
    bLayoutDirty = true;
    Update(0.0f);
}

void UCarExplodedView::BeginClose()
{
    if (IsOpen() && !bClosing)
    {
        bClosing = true;
        SetStage(0);
    }
}

void UCarExplodedView::Close()
{
    EndDrag();
    if (AActor* Actor = Preview.Get())
    {
        Actor->SetActorHiddenInGame(true);
        Actor->Destroy();
    }
    if (AActor* Actor = Source.Get())
    {
        Actor->SetActorHiddenInGame(bSourceWasHidden);
    }
    Preview.Reset();
    Source.Reset();
    Parts.Reset();
    SelectionMaterial = nullptr;
    Selection = SelectedPart = INDEX_NONE;
    Stage = 0;
    Spread = 0;
    bIsolated = bLayoutDirty = bClosing = bReturning = false;
}

void UCarExplodedView::SetStage(int32 InStage)
{
    if (bReturning || (bClosing && InStage != 0))
    {
        return;
    }
    EndDrag();
    Stage = FMath::Clamp(InStage, 0, 2);
    if (Stage == 0 && Spread > UE_KINDA_SMALL_NUMBER)
    {
        ReturnFromSpread = Spread;
        ReturnElapsed = 0.0f;
        ReturnDuration = Spread > 1.0f ? 0.94f : 0.72f;
        bReturning = true;
#if !UE_BUILD_SHIPPING
        UE_LOG(LogTemp, Display, TEXT("CarExploded return begin spread=%.2f close=%d duration=%.2fs"),
            Spread, bClosing, ReturnDuration);
#endif
    }
    if (Stage != 0)
    {
        if (AActor* Actor = Source.Get()) { Actor->SetActorHiddenInGame(true); }
        if (AActor* Actor = Preview.Get()) { Actor->SetActorHiddenInGame(false); }
    }
    for (FPart& Part : Parts)
    {
        if (bReturning && Part.Mesh.IsValid())
        {
            Part.ReturnStart = Part.Mesh->GetRelativeLocation();
        }
        Part.ManualOffset = FVector::ZeroVector;
    }
    if (Stage == 0)
    {
        Selection = SelectedPart = INDEX_NONE;
        bIsolated = false;
    }
    else
    {
        SelectedPart = INDEX_NONE;
    }
    UpdateVisibility();
    bLayoutDirty = true;
}

FVector UCarExplodedView::PositionFor(const FPart& Part) const
{
    const FVector BaseOffset = Part.Group == INDEX_NONE ? FVector::ZeroVector :
        Assemblies[Part.Group].Travel * FMath::SmoothStep(0.f, 1.f, Spread);
    const FVector Details = Part.DetailOffset * FMath::SmoothStep(1.f, 2.f, Spread);
    return Part.Home.GetLocation() + BaseOffset + Details + Part.ManualOffset;
}

void UCarExplodedView::Update(float DeltaSeconds)
{
    float ReturnAlpha = 0.0f;
    float Next = FMath::FInterpConstantTo(Spread, static_cast<float>(Stage), DeltaSeconds, 2.0f);
    if (bReturning)
    {
        ReturnElapsed = FMath::Min(ReturnDuration, ReturnElapsed + DeltaSeconds);
        ReturnAlpha = FMath::SmoothStep(0.0f, ReturnDuration, ReturnElapsed);
        Next = ReturnFromSpread * (1.0f - ReturnAlpha);
    }
    if (!bReturning && Next == Spread && !bLayoutDirty)
    {
        return;
    }
    Spread = Next;
    for (const FPart& Part : Parts)
    {
        if (UMeshComponent* Mesh = Part.Mesh.Get())
        {
            const FVector Position = bReturning
                ? FMath::Lerp(Part.ReturnStart, Part.Home.GetLocation(), ReturnAlpha) : PositionFor(Part);
            if (!Mesh->GetRelativeLocation().Equals(Position, 0.02))
            {
                Mesh->SetRelativeLocation(Position);
            }
        }
    }
#if !UE_BUILD_SHIPPING
    if (bReturning && ReturnElapsed >= ReturnDuration * 0.5f && ReturnElapsed - DeltaSeconds < ReturnDuration * 0.5f)
    {
        UE_LOG(LogTemp, Display, TEXT("CarExploded return midpoint spread=%.2f source_hidden=%d"),
            Spread, Source.IsValid() && Source->IsHidden());
        LogState();
    }
#endif
    bLayoutDirty = false;
    if (Stage == 0 && Spread == 0.0f && (!bReturning || ReturnElapsed >= ReturnDuration))
    {
        [[maybe_unused]] const bool bCompletedReturn = bReturning;
        bReturning = false;
        if (AActor* Actor = Preview.Get()) { Actor->SetActorHiddenInGame(true); }
        if (AActor* Actor = Source.Get()) { Actor->SetActorHiddenInGame(bSourceWasHidden); }
#if !UE_BUILD_SHIPPING
        if (bCompletedReturn)
        {
            const bool bPoseMatches = Preview.IsValid() && Source.IsValid() &&
                Preview->GetActorTransform().Equals(Source->GetActorTransform(), 0.01f);
            UE_LOG(LogTemp, Display, TEXT("CarExploded return settled close=%d elapsed=%.2fs pose_matches=%d"),
                bClosing, ReturnElapsed, bPoseMatches);
            LogState();
        }
#endif
    }
}

int32 UCarExplodedView::GetGroupCount() { return UE_ARRAY_COUNT(Assemblies); }
FText UCarExplodedView::GetGroupLabel(int32 Group) { return Assemblies[Group].Title; }
FName UCarExplodedView::GetGroupIcon(int32 Group) { return Assemblies[Group].Icon; }

int32 UCarExplodedView::GetNarrationClip() const
{
    return Parts.IsValidIndex(SelectedPart) && Parts[SelectedPart].WheelPart != INDEX_NONE
        ? GetGroupCount() + Parts[SelectedPart].WheelPart : Selection;
}

int32 UCarExplodedView::GetGroupPartCount(int32 Group) const
{
    int32 Count = 0;
    for (const FPart& Part : Parts)
    {
        Count += Part.Group == Group;
    }
    return Count;
}

void UCarExplodedView::SelectGroup(int32 InGroup)
{
    if (!bReturning && InGroup >= 0 && InGroup < GetGroupCount())
    {
        EndDrag();
        Selection = InGroup;
        SelectedPart = INDEX_NONE;
        UpdateVisibility();
    }
}

void UCarExplodedView::SelectPart(int32 Part, const FVector& LocalHit)
{
    Selection = Parts[Part].Group;
    SelectedPart = Stage == 2 ? Part : INDEX_NONE;
    if (SelectionMaterial)
    {
        const float Radius = FMath::Clamp(float(Parts[Part].LocalBounds.GetExtent().Size()) * .65f, 8.f, 65.f);
        SelectionMaterial->SetVectorParameterValue(TEXT("PartFocus"), FLinearColor(LocalHit.X, LocalHit.Y, LocalHit.Z, Radius));
    }
    UpdateVisibility();
}

void UCarExplodedView::ToggleIsolation()
{
    if (Selection != INDEX_NONE)
    {
        EndDrag();
        bIsolated = !bIsolated;
        UpdateVisibility();
    }
}

void UCarExplodedView::UpdateVisibility()
{
    for (const FPart& Part : Parts)
    {
        if (UMeshComponent* Mesh = Part.Mesh.Get())
        {
            Mesh->SetVisibility(!bIsolated || Part.Group == Selection);
            const bool bSelected = Stage > 0 && Selection != INDEX_NONE && Part.Group == Selection &&
                (SelectedPart == INDEX_NONE || &Part == &Parts[SelectedPart]);
            UMaterialInterface* Overlay = nullptr;
            if (bSelected && SelectionMaterial)
            {
                Overlay = SelectedPart == INDEX_NONE ? SelectionMaterial->Parent.Get() : SelectionMaterial.Get();
            }
            if (Mesh->GetOverlayMaterial() != Overlay) { Mesh->SetOverlayMaterial(Overlay); }
        }
    }
}

FText UCarExplodedView::GetSelectionLabel() const
{
    if (Parts.IsValidIndex(SelectedPart))
    {
        const FPart& Part = Parts[SelectedPart];
        const FText& Label = Part.WheelPart != INDEX_NONE ? WheelLabels[Part.WheelPart] : Part.DetailLabel;
        if (!Label.IsEmpty())
        {
            return FText::Format(LOCTEXT("SelectedDetail", "{0} · {1}"), Assemblies[Selection].Title, Label);
        }
    }
    return Selection == INDEX_NONE ? LOCTEXT("Prompt", "选择一个总成") : Assemblies[Selection].Title;
}

FText UCarExplodedView::GetSelectionDescription() const
{
    if (Parts.IsValidIndex(SelectedPart) && Parts[SelectedPart].WheelPart != INDEX_NONE)
    {
        return WheelDescriptions[Parts[SelectedPart].WheelPart];
    }
    return Selection == INDEX_NONE ? LOCTEXT("Instructions", "看向部件捏合，保持捏合可拖动。") : Assemblies[Selection].Description;
}

TOptional<FVector> UCarExplodedView::GetSelectionAnchor() const
{
    if (Parts.IsValidIndex(SelectedPart))
    {
        if (auto* Mesh = Parts[SelectedPart].Mesh.Get())
        {
            return Mesh->Bounds.Origin + FVector::UpVector * Mesh->Bounds.BoxExtent.Z;
        }
    }
    FBox Bounds(ForceInit);
    if (Selection != INDEX_NONE)
    {
        for (const FPart& Part : Parts)
        {
            if (auto* Mesh = Part.Mesh.Get(); Mesh && Part.Group == Selection)
            {
                Bounds += Mesh->Bounds.GetBox();
            }
        }
    }
    return Bounds.IsValid ? TOptional<FVector>(FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z)) : TOptional<FVector>();
}

int32 UCarExplodedView::Pick(const FVector& Origin, const FVector& Direction, FVector* LocalHit) const
{
    if (Stage == 0)
    {
        return INDEX_NONE;
    }
    const FVector End = Origin + Direction * 1800.0;
    int32 Best = INDEX_NONE;
    float Nearest = 1.f;
    for (int32 Index = 0; Index < Parts.Num(); ++Index)
    {
        const auto& Part = Parts[Index];
        const UMeshComponent* Mesh = Part.Mesh.Get();
        if (!Mesh || !Mesh->IsVisible() || Part.Group == INDEX_NONE)
        {
            continue;
        }
        const FTransform Pose = Mesh->GetComponentTransform();
        FVector Hit, Normal;
        float Time;
        if (FMath::LineExtentBoxIntersection(Part.LocalBounds.ExpandBy(0.8), Pose.InverseTransformPosition(Origin),
            Pose.InverseTransformPosition(End), FVector::ZeroVector, Hit, Normal, Time) && Time < Nearest)
        {
            if (LocalHit) { *LocalHit = Hit; }
            Nearest = Time;
            Best = Index;
        }
    }
    return Best;
}

bool UCarExplodedView::SelectAt(const FVector& Origin, const FVector& Direction)
{
    FVector LocalHit = FVector::ZeroVector;
    const int32 Part = Pick(Origin, Direction, &LocalHit);
    if (Part == INDEX_NONE)
    {
        return false;
    }
    SelectPart(Part, LocalHit);
    return true;
}

bool UCarExplodedView::BeginDrag(const FVector& Origin, const FVector& Direction, const FVector& Grip, int32 Hand)
{
    FVector LocalHit = FVector::ZeroVector;
    const int32 Part = Pick(Origin, Direction, &LocalHit);
    if (Part == INDEX_NONE)
    {
        return false;
    }
    SelectPart(Part, LocalHit);
    if (Stage != 0)
    {
        auto& Gesture = Drag.Emplace();
        Gesture.Part = Part;
        Gesture.Hand = Hand;
        Gesture.StartGrip = Grip;
        for (const auto& Item : Parts)
        {
            Gesture.StartOffsets.Add(Item.ManualOffset);
        }
    }
    return true;
}

void UCarExplodedView::UpdateDrag(const FVector& Grip)
{
    const AActor* Actor = Preview.Get();
    if (!Actor || !Drag)
    {
        return;
    }
    const FVector Moved = Actor->GetActorTransform().InverseTransformVector(Grip - Drag->StartGrip);
    const bool bIndividual = Stage == 2 && Parts[Drag->Part].WheelPart != INDEX_NONE;
    for (int32 Index = 0; Index < Parts.Num(); ++Index)
    {
        FPart& Part = Parts[Index];
        if (bIndividual ? Index == Drag->Part : Part.Group == Selection)
        {
            const FVector Offset = (Drag->StartOffsets[Index] + Moved).GetClampedToMaxSize(105.0);
            if (!Part.ManualOffset.Equals(Offset, 0.1))
            {
                Part.ManualOffset = Offset;
                bLayoutDirty = true;
            }
        }
    }
}

#if !UE_BUILD_SHIPPING
void UCarExplodedView::LogState() const
{
    int32 Highlighted = 0;
    int32 Groups = 0, Wheels = 0, Visible = 0, AtHome = 0, Moved = 0;
    for (int32 Group = 0; Group < GetGroupCount(); ++Group)
    {
        Groups += GetGroupPartCount(Group) > 0;
    }
    for (const FPart& Part : Parts)
    {
        if (auto* Mesh = Part.Mesh.Get())
        {
            Highlighted += Mesh->GetOverlayMaterial() != nullptr;
            Wheels += Part.WheelPart != INDEX_NONE;
            Visible += Mesh->IsVisible();
            AtHome += Mesh->GetRelativeLocation().Equals(Part.Home.GetLocation(), .04);
            Moved += !Part.ManualOffset.IsNearlyZero(.04);
        }
    }
    const AActor* PreviewActor = Preview.Get();
    const AActor* SourceActor = Source.Get();
    UE_LOG(LogTemp, Display, TEXT("CarExploded state open=%d stage=%d spread=%.2f meshes=%d groups=%d wheels=%d visible=%d home=%d moved=%d selected=%d part=%d isolated=%d dragging=%d original_visible=%d preview_visible=%d aligned=%d preview_id=%u highlighted=%d"),
        IsOpen(), Stage, Spread, Parts.Num(), Groups, Wheels, Visible, AtHome, Moved, Selection,
        Parts.IsValidIndex(SelectedPart) ? Parts[SelectedPart].WheelPart : INDEX_NONE, bIsolated, IsDragging(),
        SourceActor && !SourceActor->IsHidden(), PreviewActor && !PreviewActor->IsHidden(),
        PreviewActor && SourceActor && PreviewActor->GetActorTransform().Equals(SourceActor->GetActorTransform(), .01),
        PreviewActor ? PreviewActor->GetUniqueID() : 0, Highlighted);
}

bool UCarExplodedView::GetTestRay(FVector& Origin, FVector& Direction) const
{
    for (int32 Index = 0; Index < Parts.Num(); ++Index)
    {
        const auto& Part = Parts[Index];
        if (Part.Group != FrontLeft || Part.WheelPart != Tire || !Part.Mesh.IsValid())
        {
            continue;
        }
        const FVector Center = Part.Mesh->Bounds.Origin;
        const FVector Right = Preview->GetActorRightVector();
        Origin = Center + Right * 75.0;
        Direction = -Right;
        if (Pick(Origin, Direction) == Index)
        {
            return true;
        }
    }
    return false;
}
#endif

#undef LOCTEXT_NAMESPACE
