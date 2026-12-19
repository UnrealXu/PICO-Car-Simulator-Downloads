#include "CarDriveMap.h"
#include "CarRoadFeatures.h"

#include "Algo/BinarySearch.h"
#include "Brushes/SlateImageBrush.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundCue.h"
#include "Widgets/Images/SImage.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

#define LOCTEXT_NAMESPACE "CarDriveMap"

namespace
{
constexpr double LaneEdge = FCarDriveRoute::LaneWidthCm * 2.0;
constexpr double ShoulderWidth = 135.0;
constexpr double ShoulderEdge = LaneEdge + ShoulderWidth;
constexpr double TrafficViewRange = 31500.0;
constexpr int32 TrafficPoolSize = 12;
constexpr double ContactClearance = 1.6;

struct FTrafficStyle
{
    const TCHAR* Mesh;
    double HalfLength;
    double HalfWidth;
    double HalfTrack;
    double FrontAxle;
    double RearAxle;
    double SecondRearAxle;
    float SpeedFactor;
};

// These dimensions match the authored meshes, including the truck's third axle.
constexpr FTrafficStyle TrafficStyles[] = {
    {TEXT("SM_RoadTrafficSedan"), 240, 106, 78.75, 136, -139, -139, 1.f},
    {TEXT("SM_RoadTrafficVan"),   270, 116, 88.0, 157, -157, -157, .91f},
    {TEXT("SM_RoadTrafficTruck"), 525, 132, 99.0, 365, -378, -235, .79f}
};

struct FTrafficBox
{
    FVector Center;
    FVector Forward;
    FVector Right;
    double HalfLength;
    double HalfWidth;

    double ExtentAlong(const FVector& Axis) const
    {
        return FMath::Abs(Forward | Axis) * HalfLength + FMath::Abs(Right | Axis) * HalfWidth;
    }
};

FTrafficBox PlayerTrafficBox(const FTransform& Pose)
{
    // The factory rig pivot sits 117 cm ahead of the center between the axles.
    const FVector Forward = -Pose.GetUnitAxis(EAxis::X).GetSafeNormal2D();
    return {Pose.TransformPosition(FVector(117, 0, 0)), Forward, FVector::CrossProduct(FVector::UpVector, Forward), 247, 110};
}

double TrafficOverlap(const FTrafficBox& A, const FTrafficBox& B)
{
    double Penetration = TNumericLimits<double>::Max();
    for (const FVector& Axis : {A.Forward, A.Right, B.Forward, B.Right})
    {
        Penetration = FMath::Min(Penetration, A.ExtentAlong(Axis) + B.ExtentAlong(Axis) - FMath::Abs((A.Center - B.Center) | Axis));
    }
    return Penetration;
}

double OncomingLane(int32 Lane)
{
    return -(Lane + 0.5) * FCarDriveRoute::LaneWidthCm;
}

const FVector SaltLake[] = {
    {-85,0,0}, {0,0,0}, {150,0,0}, {360,1,0}, {630,8,0.7}, {890,42,2.2},
    {1110,123,3.5}, {1410,206,4}, {1720,213,2}, {2070,195,1.0}, {2420,174,1},
    {2750,184,2}, {3060,251,3}, {3380,356,4.2}, {3740,415,4.8}, {4100,419,3.6},
    {4450,404,2.3}, {4750,367,2.0}, {5000,351,2.0}
};
const FVector Mountain[] = {
    {-85,0,0}, {0,0,0}, {90,0,0.5}, {205,23,4}, {302,89,10}, {399,114,15},
    {505,81,20}, {611,29,23}, {716,32,18}, {825,108,12}, {928,170,12},
    {1031,180,15}, {1130,161,18}, {1320,89,26}, {1530,64,39}, {1770,110,51},
    {1980,233,62}, {2190,300,65}, {2415,274,58}, {2590,199,48}, {2830,115,36},
    {3070,99,23}, {3260,171,17}, {3485,285,19}, {3710,316,26}, {3910,273,35},
    {4140,177,44}, {4360,155,48}, {4550,202,44}, {4770,282,38}, {5000,310,36}
};
const FVector Coast[] = {
    {-85,0,0}, {0,0,0}, {112,0,0.5}, {253,-9,1}, {361,2,1.3}, {488,35,1.8},
    {615,40,1.8}, {737,33,1.8}, {900,94,2.2}, {1160,192,3.8}, {1440,243,5.0},
    {1720,235,3.7}, {1980,155,2.4}, {2230,101,2.2}, {2510,105,3.1}, {2790,206,4.9},
    {3050,345,5.2}, {3300,402,4.6}, {3540,394,3.3}, {3820,323,2.7}, {4070,294,2.3},
    {4330,335,2.7}, {4610,416,3.1}, {4860,462,2.7}, {5000,465,2.5}
};

FVector RightOf(const FVector& Tangent)
{
    return FVector::CrossProduct(FVector::UpVector, Tangent).GetSafeNormal();
}

TConstArrayView<FVector> GetKnots(ECarDriveMap Map)
{
    switch (Map)
    {
    case ECarDriveMap::SaltLake: return MakeArrayView(SaltLake);
    case ECarDriveMap::Mountain: return MakeArrayView(Mountain);
    case ECarDriveMap::Coast: return MakeArrayView(Coast);
    default: return {};
    }
}

UMaterialInstanceDynamic* Finish(AActor& Owner, UMaterialInterface* Base, const FLinearColor& Color)
{
    auto* Material = UMaterialInstanceDynamic::Create(Base, &Owner);
    Material->SetVectorParameterValue(TEXT("Color"), Color);
    return Material;
}

// Each strip uses the same sampled x/y/z geometry as the driving surface.
void AddStrip(UProceduralMeshComponent& Mesh, int32 Section, TConstArrayView<FCarRoadSample> Rows,
    TConstArrayView<double> Columns, TFunctionRef<FVector(const FCarRoadSample&, double)> Position,
    UMaterialInterface* Material)
{
    TArray<FVector> Vertices, Normals;
    TArray<FVector2D> UV;
    TArray<int32> Indices;
    const int32 Width = Columns.Num();
    Vertices.Reserve(Rows.Num() * Width);
    UV.Reserve(Rows.Num() * Width);
    const FVector Origin = Mesh.GetComponentLocation();
    for (const FCarRoadSample& Row : Rows)
    {
        for (double Across : Columns)
        {
            const FVector P = Position(Row, Across);
            Vertices.Add(P - Origin);
            UV.Emplace(P.X / 250.0, P.Y / 250.0);
        }
    }
    Normals.Init(FVector::ZeroVector, Vertices.Num());
    for (int32 Row = 0; Row + 1 < Rows.Num(); ++Row)
    {
        for (int32 Col = 0; Col + 1 < Width; ++Col)
        {
            const int32 A = Row * Width + Col;
            const int32 B = A + 1;
            const int32 C = A + Width;
            const int32 D = C + 1;
            Indices.Append({A, B, C, B, D, C});
            const FVector First = FVector::CrossProduct(Vertices[C] - Vertices[A], Vertices[B] - Vertices[A]);
            const FVector Second = FVector::CrossProduct(Vertices[C] - Vertices[D], Vertices[B] - Vertices[D]) * -1;
            Normals[A] += First;
            Normals[B] += First + Second;
            Normals[C] += First + Second;
            Normals[D] += Second;
        }
    }
    for (FVector& Normal : Normals)
    {
        Normal = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    }
    Mesh.CreateMeshSection_LinearColor(Section, Vertices, Indices, Normals, UV, {}, {}, false);
    Mesh.SetMaterial(Section, Material);
}

FVector SurfacePosition(const FCarRoadSample& Row, double Across, double Lift = 0)
{
    return Row.Center + RightOf(Row.Tangent) * Across + FVector(0, 0, Lift);
}

double TerrainLift(ECarDriveMap Map, double Distance, double Across, double HeightAboveFloor)
{
    const double Side = FMath::Sign(Across);
    const double Width = FMath::Abs(Across);
    const double Ridge = FMath::Sin(Distance / 5700 + Side) * .50 + FMath::Sin(Distance / 3800 + Side * 2) * .27;
    const double Rise = FMath::Sin(FMath::Clamp((Width - 150) / 8500.0, 0.0, 1.0) * UE_PI);
    const double Fade = FMath::SmoothStep(5000.0, 14500.0, Distance);
    const double Peak = Map == ECarDriveMap::Mountain ? (Side > 0 ? 3850.0 : 1600.0)
        : (Map == ECarDriveMap::Coast ? 450.0 : (Side > 0 ? 650.0 : 135.0));
    const double Slope = FMath::SmoothStep(350.0, 8700.0, Width);
    const double Outcrops = Map == ECarDriveMap::Mountain
        ? FMath::Sin(Distance / 1040 + Width / 990) * FMath::Sin(Distance / 740 + Side * Width / 1600) * 0.13
        : 0.0;
    return -HeightAboveFloor * Slope + Rise * Fade * Peak * (0.67 + Ridge * .39 + Outcrops) - 45.0 * Slope;
}

void AddBatch(AActor& Owner, UStaticMesh* Shape, UMaterialInterface* Material, const TArray<FTransform>& Instances, int32 CullDistance)
{
    if (!Shape || Instances.IsEmpty())
    {
        return;
    }
    auto* Batch = NewObject<UHierarchicalInstancedStaticMeshComponent>(&Owner);
    Batch->SetupAttachment(Owner.GetRootComponent());
    Batch->SetStaticMesh(Shape);
    if (Material)
    {
        Batch->SetMaterial(0, Material);
    }
    Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Batch->SetCanEverAffectNavigation(false);
    Batch->SetCastShadow(false);
    Batch->SetCullDistances(CullDistance * 9 / 10, CullDistance);
    Batch->AddInstances(Instances, false, false, false);
    Batch->RegisterComponent();
}

int32 AddScenery(AActor& Owner, UStaticMesh* Cube, UStaticMesh* Rock, UMaterialInterface* Base,
    ECarDriveMap Map, const FCarDriveRoute& Route)
{
    TArray<FTransform> Dash, Bollards, Reflectors, Railing, Gravel, Buildings, Roofs, Windows, Repairs;
    FRandomStream Random(784 + static_cast<int32>(Map));
    const double Length = Route.Length();
    const double GroundZ = Route.Samples[0].Center.Z;
    const FVector TerrainRight = RightOf(Route.Samples[0].Tangent);
    const auto VergePoint = [&](const FCarRoadSample& Row, double Across)
    {
        const double Side = FMath::Sign(Across);
        return SurfacePosition(Row, Side * Row.HalfWidth,
            TerrainLift(Map, Row.Distance, Across, Row.Center.Z - GroundZ) - 1.0) + TerrainRight * Across;
    };
    int32 Rejected = 0;
    const auto FitsVerge = [&](const UStaticMesh* Shape, const FTransform& Transform)
    {
        if (!Shape)
        {
            return false;
        }
        const FBox Bounds = Shape->GetBoundingBox().TransformBy(Transform);
        const auto Placement = Route.Project(Bounds.GetCenter());
        const bool bClear = Placement.Offset >= Placement.HalfWidth + Bounds.GetExtent().Size2D() + 55.0 &&
            !Route.IsTunnelAt(Placement.Distance, 3200.0, 2100.0);
        Rejected += !bClear;
        return bClear;
    };
    for (double Distance = 500; Distance < Length - 600; Distance += 900)
    {
        const FCarRoadSample Row = Route.Sample(Distance);
        const FQuat Facing = Row.Tangent.Rotation().Quaternion();
        if (!Route.IsTunnelAt(Distance, 200.0, 200.0))
        {
            for (double Side : {-1.0, 1.0})
            {
                Dash.Emplace(Facing, SurfacePosition(Row, Side * FCarDriveRoute::LaneWidthCm, 1.1), FVector(3.9, .125, .01));
            }
        }
        if (int32(Distance / 900) % 3 != 0 || Route.IsTunnelAt(Distance, 1400, 1400))
        {
            continue;
        }
        for (double Side : {-1.0, 1.0})
        {
            const double Verge = Row.HalfWidth + 72;
            Bollards.Emplace(Facing, SurfacePosition(Row, Side * Verge, 43), FVector(.13, .14, .86));
            Reflectors.Emplace(Facing, SurfacePosition(Row, Side * Verge, 74), FVector(.145, .16, .17));
            const double Across = Side * Random.FRandRange(180, Map == ECarDriveMap::Mountain ? 1250 : 820);
            const double RockScale = Map == ECarDriveMap::Mountain ? Random.FRandRange(0.5, 2.8) : Random.FRandRange(.22, .65);
            const FVector Place = VergePoint(Row, Across);
            const FTransform Stone(FRotator(0, Random.FRandRange(0, 360), 0), Place, FVector(RockScale));
            if (FitsVerge(Rock, Stone))
            {
                Gravel.Add(Stone);
            }
        }
        Repairs.Emplace(Facing, SurfacePosition(Row, Random.FRandRange(-300, 300), 1.0),
            FVector(Random.FRandRange(1.7, 7.7), Random.FRandRange(.12, .37), .01));
    }

    const double GuardStart = FCarDriveRoute::StagingCm + 12800;
    const double GuardEnd = Length - 14500;
    for (double Distance = GuardStart; Distance < GuardEnd; Distance += 560)
    {
        const double Interval = FMath::Fmod(Distance - GuardStart, 78500.0);
        if (Interval > (Map == ECarDriveMap::Mountain ? 62000.0 : (Map == ECarDriveMap::Coast ? 29000.0 : 12500.0)) ||
            Route.IsTunnelAt(Distance, 1700.0, 1600.0))
        {
            continue;
        }
        const FCarRoadSample Row = Route.Sample(Distance);
        const double Edge = -(Row.HalfWidth + 40);
        const FQuat Facing = Row.Tangent.Rotation().Quaternion();
        Railing.Emplace(Facing, SurfacePosition(Row, Edge, 66), FVector(5.73, .09, .23));
        Railing.Emplace(Facing, SurfacePosition(Row, Edge, 37), FVector(.10, .16, .76));
    }

    if (Map == ECarDriveMap::Mountain && Rock)
    {
        const FBoxSphereBounds Bounds = Rock->GetBounds();
        for (double Distance = 13200; Distance < Length - 5200; Distance += 3700)
        {
            const FCarRoadSample Row = Route.Sample(Distance);
            const double Across = Random.FRandRange(1700, 3400);
            const FVector Scale(Random.FRandRange(610, 1520) / FMath::Max(1.0, Bounds.BoxExtent.X),
                Random.FRandRange(280, 680) / FMath::Max(1.0, Bounds.BoxExtent.Y),
                Random.FRandRange(190, 470) / FMath::Max(1.0, Bounds.BoxExtent.Z));
            const FVector RockBase(Bounds.Origin.X, Bounds.Origin.Y, Bounds.Origin.Z - Bounds.BoxExtent.Z);
            const auto Rotation = FRotator(0, Random.FRandRange(0, 360), 0).Quaternion();
            const FVector Location = VergePoint(Row, Across) - FVector::UpVector * 245.0;
            const FTransform Stone(Rotation, Location - Rotation.RotateVector(RockBase * Scale), Scale);
            if (FitsVerge(Rock, Stone))
            {
                Gravel.Add(Stone);
            }
        }
    }
    for (double Distance : {FCarDriveRoute::StagingCm - 1500.0, Length - 2000.0})
    {
        const FCarRoadSample Row = Route.Sample(Distance);
        const FQuat Facing = Row.Tangent.Rotation().Quaternion();
        for (int32 Space = 0; Space <= 5; ++Space)
        {
            const FVector Point = SurfacePosition(Row, Row.HalfWidth - 320, 2.2) + Row.Tangent * (Space * 290 - 725);
            Bollards.Emplace(Facing, Point, FVector(.10, 5.5, .011));
        }
    }

    if (Map == ECarDriveMap::Coast)
    {
        for (double Distance : Route.Crossings)
        {
            const FCarRoadSample Row = Route.Sample(Distance);
            const FQuat Facing = Row.Tangent.Rotation().Quaternion();
            for (double Across = -680; Across <= 680; Across += 80)
            {
                Bollards.Emplace(Facing, SurfacePosition(Row, Across, 1.8), FVector(3.3, .35, .012));
            }
        }
        for (double Distance = 48900; Distance < Length - 5000; Distance += 1970)
        {
            if (FMath::Fmod(Distance - 48900, 92000.0) > 37500.0)
            {
                continue;
            }
            const FCarRoadSample Row = Route.Sample(Distance);
            const double Height = Random.FRandRange(620, 1220);
            const double Across = Random.FRandRange(1260, 1740);
            const FVector Foundation = VergePoint(Row, Across) - FVector::UpVector * 45.0;
            const FQuat Facing = Row.Tangent.Rotation().Quaternion();
            const FTransform Building(Facing, Foundation + FVector::UpVector * (Height * .5), FVector(12.2, 11, Height / 100));
            if (!FitsVerge(Cube, Building))
            {
                continue;
            }
            Buildings.Add(Building);
            Roofs.Emplace(Facing, Foundation + FVector::UpVector * (Height + 21), FVector(12.7, 11.5, .42));
            for (double Along : {-390.0, 0.0, 390.0})
            {
                for (double Floor = 342; Floor < Height - 105; Floor += 300)
                {
                    Windows.Emplace(Facing, Foundation + FVector::UpVector * Floor - RightOf(Row.Tangent) * 553.0 + Row.Tangent.GetSafeNormal2D() * Along,
                        FVector(1.9, .09, 1.3));
                }
            }
        }
    }

    const auto Cubes = [&](const TArray<FTransform>& Items, FLinearColor Color, int32 CullDistance = 42500)
    {
        if (!Items.IsEmpty())
        {
            AddBatch(Owner, Cube, Finish(Owner, Base, Color), Items, CullDistance);
        }
    };
    Cubes(Dash, FLinearColor(.86f, .88f, .83f), 31500);
    Cubes(Bollards, FLinearColor(.86f, .88f, .81f));
    Cubes(Reflectors, FLinearColor(.58f, .075f, .029f));
    Cubes(Railing, FLinearColor(.43f, .48f, .50f));
    Cubes(Repairs, FLinearColor(.062f, .065f, .062f));
    Cubes(Buildings, FLinearColor(.69f, .62f, .49f));
    Cubes(Roofs, FLinearColor(.33f, .18f, .14f));
    Cubes(Windows, FLinearColor(.16f, .26f, .30f));
    AddBatch(Owner, Rock, nullptr, Gravel, 53500);
    return Rejected;
}
}

FCarRoadProjection FCarDriveRoute::Project(const FVector& Position) const
{
    FCarRoadProjection Result;
    if (Samples.Num() < 2)
    {
        return Result;
    }
    // The authored routes are monotonic along their approach heading. Bounds on that axis
    // rule out distant sections without paying for a full 5 km scan on each driving frame.
    const FVector Axis = Samples[0].Tangent.GetSafeNormal2D();
    const double Along = Position | Axis;
    const auto AlongAxis = [&Axis](const FCarRoadSample& Sample) { return Sample.Center | Axis; };
    const int32 Pivot = FMath::Clamp(Algo::LowerBoundBy(Samples, Along, AlongAxis), 1, Samples.Num() - 1);
    double Nearest = TNumericLimits<double>::Max();
    int32 Best = Pivot;
    double Alpha = 0.0;
    const auto Test = [&](int32 Index)
    {
        const auto& A = Samples[Index - 1];
        const auto& B = Samples[Index];
        const FVector Edge = B.Center - A.Center;
        const FVector Delta = Position - A.Center;
        const double T = FMath::Clamp((Delta.X * Edge.X + Delta.Y * Edge.Y) / Edge.SizeSquared2D(), 0.0, 1.0);
        const FVector Point = A.Center + T * Edge;
        const double Distance = FVector::DistSquared2D(Position, Point);
        if (Distance < Nearest)
        {
            Nearest = Distance;
            Best = Index;
            Alpha = T;
        }
    };
    Test(Pivot);
    for (int32 Index = Pivot - 1; Index > 0 && FMath::Square(Along - AlongAxis(Samples[Index])) <= Nearest; --Index)
    {
        Test(Index);
    }
    for (int32 Index = Pivot + 1; Index < Samples.Num() && FMath::Square(AlongAxis(Samples[Index - 1]) - Along) <= Nearest; ++Index)
    {
        Test(Index);
    }
    const auto& A = Samples[Best - 1];
    const auto& B = Samples[Best];
    Result.Height = FMath::Lerp(A.Center.Z, B.Center.Z, Alpha);
    Result.HalfWidth = FMath::Lerp(A.HalfWidth, B.HalfWidth, Alpha);
    Result.Tangent = FMath::Lerp(A.Tangent, B.Tangent, Alpha).GetSafeNormal();
    Result.Offset = FMath::Sqrt(Nearest);
    Result.SignedOffset = (Position - FMath::Lerp(A.Center, B.Center, Alpha)) | RightOf(Result.Tangent);
    Result.Distance = FMath::Lerp(A.Distance, B.Distance, Alpha);
    return Result;
}

FCarRoadSample FCarDriveRoute::Sample(double Distance) const
{
    const int32 Upper = FMath::Clamp(Algo::LowerBoundBy(Samples, Distance, &FCarRoadSample::Distance), 1, Samples.Num() - 1);
    const auto& A = Samples[Upper - 1];
    const auto& B = Samples[Upper];
    const double Alpha = FMath::Clamp((Distance - A.Distance) / (B.Distance - A.Distance), 0.0, 1.0);
    return {FMath::Lerp(A.Center, B.Center, Alpha), FMath::Lerp(A.Tangent, B.Tangent, Alpha).GetSafeNormal(),
        FMath::Lerp(A.HalfWidth, B.HalfWidth, Alpha), FMath::Lerp(A.Distance, B.Distance, Alpha)};
}

bool FCarDriveRoute::IsTunnelAt(double Distance, double Before, double After) const
{
    return Tunnels.ContainsByPredicate([=](const FCarRoadTunnel& Tunnel)
    {
        return Distance >= Tunnel.Entrance - Before && Distance <= Tunnel.Exit + After;
    });
}

int32 FCarDriveRoute::GetSpeedLimitKph(double Distance) const
{
    if (Distance >= Length() - 8600.0)
    {
        return Distance >= Length() - 2700.0 ? 20 : 40;
    }
    if (Crossings.ContainsByPredicate([Distance](double Crossing) { return FMath::Abs(Distance - Crossing) < 4600.0; }))
    {
        return 40;
    }
    return IsTunnelAt(Distance, 5700.0, 4900.0) ? FMath::Min(50, PostedSpeedKph) : PostedSpeedKph;
}

TArray<FVector> FCarDriveRoute::Centerline(double LaneOffset) const
{
    TArray<FVector> Line;
    Line.Reserve(Samples.Num());
    for (const auto& Row : Samples)
    {
        Line.Add(SurfacePosition(Row, LaneOffset));
    }
    return Line;
}

FCarDriveRoute UCarDriveMap::BuildRoute(ECarDriveMap Map, const FTransform& Showroom)
{
    FCarDriveRoute Route;
    const TConstArrayView<FVector> Knots = GetKnots(Map);
    if (Knots.IsEmpty())
    {
        return Route;
    }
    const FVector Forward = -Showroom.GetUnitAxis(EAxis::X).GetSafeNormal2D();
    const FVector Side = RightOf(Forward);
    // Clear the authored salt surface and its raised cracks on both render paths.
    constexpr double RoadLift = 32.0;
    const FVector Start = Showroom.GetLocation() - Side * FCarDriveRoute::PlayerLaneCm + FVector(0, 0, RoadLift - FCarDriveRoute::BodyHeightCm);
    int32 StartIndex = 0;
    for (int32 Index = 0; Index + 1 < Knots.Num(); ++Index)
    {
        const FVector& A = Knots[Index];
        const FVector& B = Knots[Index + 1];
        const FVector TangentA = Index > 0 ? (B - Knots[Index - 1]) * .5 : B - A;
        const FVector TangentB = Index + 2 < Knots.Num() ? (Knots[Index + 2] - A) * .5 : B - A;
        const int32 Steps = FMath::CeilToInt(FVector::Dist(A, B) / 4.0);
        for (int32 Step = (Index == 0 ? 0 : 1); Step <= Steps; ++Step)
        {
            const double Alpha = double(Step) / Steps;
            const FVector P = FMath::CubicInterp(A, TangentA, B, TangentB, Alpha);
            const FVector V = FMath::CubicInterpDerivative(A, TangentA, B, TangentB, Alpha);
            const FVector Center = Start + 100 * (Forward * P.X + Side * P.Y + FVector::UpVector * P.Z);
            const FVector Tangent = (Forward * V.X + Side * V.Y + FVector::UpVector * V.Z).GetSafeNormal();
            const double Distance = Route.Samples.IsEmpty() ? 0.0 :
                Route.Samples.Last().Distance + FVector::Dist(Route.Samples.Last().Center, Center);
            const double Parking = FMath::Max(1.0 - FMath::SmoothStep(17.0, 53.0, FMath::Abs(P.X + 15.0)),
                FMath::SmoothStep(Knots.Last().X - 75.0, Knots.Last().X - 35.0, P.X));
            Route.Samples.Add({Center, Tangent, FMath::Lerp(ShoulderEdge, 1630.0, Parking), Distance});
        }
        if (Index == 0)
        {
            StartIndex = Route.Samples.Num() - 1;
        }
    }
    const double Staging = Route.Samples[StartIndex].Distance;
    const double Scale = FCarDriveRoute::DriveLengthCm / (Route.Length() - Staging);
    Route.PostedSpeedKph = Map == ECarDriveMap::SaltLake ? 70 : (Map == ECarDriveMap::Mountain ? 60 : 50);
    if (Map == ECarDriveMap::Mountain)
    {
        Route.Tunnels.Add({Staging + 123000.0, Staging + 161000.0});
    }
    else if (Map == ECarDriveMap::Coast)
    {
        Route.Tunnels.Add({Staging + 207000.0, Staging + 234500.0});
        for (double Distance : {42400.0, 70900.0, 163500.0, 254500.0, 365500.0, 455500.0})
        {
            Route.Crossings.Add(Staging + Distance);
        }
    }
    for (int32 Index = StartIndex + 1; Index < Route.Samples.Num(); ++Index)
    {
        auto& Row = Route.Samples[Index];
        Row.Center = Start + (Row.Center - Start) * Scale;
        Row.Distance = Staging + (Row.Distance - Staging) * Scale;
    }
    for (int32 Index = StartIndex; Index < Route.Samples.Num() - 1; Index += 8)
    {
        Route.Overview.Add(Route.Samples[Index].Center);
    }
    Route.Overview.Add(Route.Samples.Last().Center);
    return Route;
}

FText UCarDriveMap::GetName(ECarDriveMap Map)
{
    switch (Map)
    {
    case ECarDriveMap::SaltLake: return LOCTEXT("SaltLake", "盐湖试驾公路");
    case ECarDriveMap::Mountain: return LOCTEXT("Mountain", "山间观景公路");
    case ECarDriveMap::Coast: return LOCTEXT("Coast", "滨海小镇");
    default: return LOCTEXT("Showroom", "盐湖展厅");
    }
}

FText UCarDriveMap::GetDescription(ECarDriveMap Map)
{
    switch (Map)
    {
    case ECarDriveMap::SaltLake: return LOCTEXT("SaltLakeDescription", "双向四车道 · 盐湖长直道与观景停车区");
    case ECarDriveMap::Mountain: return LOCTEXT("MountainDescription", "双向四车道 · 连续缓弯与山腰护栏");
    case ECarDriveMap::Coast: return LOCTEXT("CoastDescription", "双向四车道 · 沿海公路与街区建筑");
    default: return LOCTEXT("ShowroomDescription", "返回车辆展示区");
    }
}

bool UCarDriveMap::Select(ECarDriveMap Map, const FTransform& Showroom, AActor* PlayerCar)
{
    SetTrafficPlayer(PlayerCar);
    if (Map == Selected)
    {
        return true;
    }
    if (Map == ECarDriveMap::Showroom)
    {
        if (Scenery)
        {
            StopTraffic();
            Scenery->Destroy();
            Scenery = nullptr;
        }
        RestoreRoadBackdrop();
        Route = {};
        Selected = Map;
        return true;
    }

    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    UMaterialInterface* SurfaceMaterial = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/M_DriveRoadSurface.M_DriveRoadSurface"));
    FCarDriveRoute Next = BuildRoute(Map, Showroom);
    if (!Cube || !Material || Next.Samples.Num() < 2)
    {
        return false;
    }

    AActor* Scene = GetWorld()->SpawnActor<AActor>();
    if (!Scene)
    {
        return false;
    }
    Scene->SetActorHiddenInGame(true);
    auto* Root = NewObject<USceneComponent>(Scene);
    Scene->SetRootComponent(Root);
    Root->RegisterComponent();
    UMaterialInterface* SurfaceBase = SurfaceMaterial ? SurfaceMaterial : Material;
    const double Floor = Next.Samples[0].Center.Z;
    UMaterialInterface* Asphalt = Finish(*Scene, SurfaceBase, FLinearColor(.075f, .080f, .084f));
    UMaterialInterface* Shoulder = Finish(*Scene, SurfaceBase, FLinearColor(.30f, .268f, .218f));
    UMaterialInterface* EdgeLine = Finish(*Scene, Material, FLinearColor(.86f, .88f, .83f));
    UMaterialInterface* Median = Finish(*Scene, Material, FLinearColor(.86f, .62f, .13f));
    UMaterialInterface* Land = Finish(*Scene, SurfaceBase, Map == ECarDriveMap::Mountain ?
        FLinearColor(.25f, .235f, .181f) : FLinearColor(.48f, .418f, .33f));
    UMaterialInterface* Water = Map == ECarDriveMap::Coast ? Finish(*Scene, Material, FLinearColor(.084f, .255f, .29f)) : nullptr;
    if (auto* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
    {
        auto* Ground = NewObject<UStaticMeshComponent>(Scene, TEXT("RoadDistantGround"));
        Ground->SetupAttachment(Root);
        Ground->SetStaticMesh(Plane);
        Ground->SetMaterial(0, Land);
        FVector Midpoint = (Next.Samples[0].Center + Next.Samples.Last().Center) * .5;
        Midpoint.Z = Floor - 165.0;
        Ground->SetRelativeLocation(Midpoint);
        Ground->SetRelativeScale3D(FVector(9600, 9600, 1));
        Ground->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Ground->SetCanEverAffectNavigation(false);
        Ground->SetCastShadow(false);
        Ground->RegisterComponent();
    }
    const FVector CorridorRight = RightOf(Next.Samples[0].Tangent);
    constexpr int32 SamplesPerChunk = 57;
    int32 Chunks = 0;
    for (int32 First = 0; First + 1 < Next.Samples.Num(); First += SamplesPerChunk)
    {
        ++Chunks;
        auto* Mesh = NewObject<UProceduralMeshComponent>(Scene);
        Mesh->SetupAttachment(Root);
        Mesh->SetRelativeLocation(Next.Samples[First].Center);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCastShadow(false);
        Mesh->SetCullDistance(100000.0f);
        Mesh->RegisterComponent();
        // Neighboring chunks share an end row for seamless edges and independently cull at distance.
        const auto Rows = MakeArrayView(Next.Samples).Slice(First, FMath::Min(SamplesPerChunk + 1, Next.Samples.Num() - First));
        const double Center[] = {-1, 1};
        AddStrip(*Mesh, 0, Rows, MakeArrayView(Center), [](const FCarRoadSample& Row, double Side)
            { return SurfacePosition(Row, Side * (Row.HalfWidth - ShoulderWidth)); }, Asphalt);
        int32 Section = 1;
        for (double Side : {-1.0, 1.0})
        {
            const double ShoulderColumns[] = {Side < 0 ? 0.0 : -ShoulderWidth, Side < 0 ? ShoulderWidth : 0.0};
            AddStrip(*Mesh, Section++, Rows, MakeArrayView(ShoulderColumns), [Side](const auto& Row, double X)
                { return SurfacePosition(Row, Side * Row.HalfWidth + X, -.2); }, Shoulder);
            const double MarkingColumns[] = {-6, 6};
            AddStrip(*Mesh, Section++, Rows, MakeArrayView(MarkingColumns), [Side](const auto& Row, double X)
                { return SurfacePosition(Row, Side * (LaneEdge - 10) + X, 1.1); }, EdgeLine);
            AddStrip(*Mesh, Section++, Rows, MakeArrayView(MarkingColumns), [Side](const auto& Row, double X)
                { return SurfacePosition(Row, Side * 15.0 + X, 1.2); }, Median);
            const double TerrainColumns[] = {0, 260, 720, 1350, 2450, 4000, 6000, 8700, 18000, 28000};
            AddStrip(*Mesh, Section++, Rows, MakeArrayView(TerrainColumns), [Map, Side, Floor, CorridorRight, &Next](const auto& Row, double X)
            {
                const double Width = Side < 0 ? 28000 - X : X;
                double Lift = TerrainLift(Map, Row.Distance, Side * Width, Row.Center.Z - Floor);
                if (Next.IsTunnelAt(Row.Distance, 420.0, 420.0) && Width < 720.0)
                {
                    Lift = FMath::Min(Lift, -5.0);
                }
                // Align the far edge with the approach axis. Every terrain row stays behind its shoulder edge.
                return SurfacePosition(Row, Side * Row.HalfWidth, Lift - 1.0) + CorridorRight * (Side * Width);
            }, Land);
        }
        if (Water)
        {
            const double WaterColumns[] = {-42000, -5500};
            AddStrip(*Mesh, Section, Rows, MakeArrayView(WaterColumns), [Floor, CorridorRight](const auto& Row, double X)
            {
                FVector P = SurfacePosition(Row, -Row.HalfWidth) + CorridorRight * X;
                P.Z = Floor + 37;
                return P;
            }, Water);
        }
    }
    UStaticMesh* Rock = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/CarConfigurator/Configurator/Art/SaltFlats/ScatterProps/SM_rock_med_2.SM_rock_med_2"));
    const int32 Filtered = AddScenery(*Scene, Cube, Rock, Material, Map, Next);
    const auto Features = CarRoadFeatures::Build(*Scene, Cube, Material, Asphalt, EdgeLine, Land, Next, Map);
    if (Scenery)
    {
        RestoreRoadBackdrop();
        StopTraffic();
        Scenery->Destroy();
    }
    Scenery = Scene;
    Route = MoveTemp(Next);
    Selected = Map;
    FacedSigns = Features.Signs;
    TunnelFixtures = Features.Lamps;
    RejectedObstructions = Filtered;
    SetSceneVisible(true);
    StartTraffic();
    UE_LOG(LogTemp, Display, TEXT("CarDriveMap selected=%d length_m=%.1f samples=%d rock=%d surface=%d lanes=4 chunks=%d signs=%d tunnels=%d lamps=%d scenery_rejected=%d backdrop_hidden=%d road_visible=%d"),
        static_cast<int32>(Map), (Route.Length() - FCarDriveRoute::StagingCm) / 100.0,
        Route.Samples.Num(), Rock != nullptr, SurfaceMaterial != nullptr, Chunks, FacedSigns, Route.Tunnels.Num(), TunnelFixtures,
        RejectedObstructions, HiddenBackdrop.Num() + HiddenBackdropInstances.Num(), bSceneVisible && !Scenery->IsHidden());
    return true;
}

void UCarDriveMap::SetSceneVisible(bool bVisible)
{
    if (!Scenery || (bSceneVisible == bVisible && Scenery->IsHidden() == !bVisible))
    {
        return;
    }
    bSceneVisible = bVisible;
    if (!bVisible)
    {
        for (const auto& Audio : LaneAudio) { Audio->Stop(); }
    }
    if (Scenery)
    {
        Scenery->SetActorHiddenInGame(!bVisible);
        if (bVisible)
        {
            ApplyRoadBackdrop();
        }
        else
        {
            RestoreRoadBackdrop();
        }
    }
}

bool UCarDriveMap::GetVehicleTunnelState(const FVector& Location, bool bApproach) const
{
    if (!bSceneVisible || Route.Tunnels.IsEmpty())
    {
        return false;
    }
    const auto Probe = Route.Project(Location);
    const double Transition = bApproach ? 3300.0 : 0.0;
    return FMath::Abs(Probe.SignedOffset) < FCarDriveRoute::TunnelWallCm && Route.IsTunnelAt(Probe.Distance, Transition, Transition);
}

void UCarDriveMap::ApplyRoadBackdrop()
{
    if (Route.Samples.IsEmpty())
    {
        return;
    }
    const auto OccupiesRoad = [this](const FBox& Bounds)
    {
        const auto OverlapsSegment = [&Bounds](const FVector& A, const FVector& B, double HalfWidth)
        {
            const double Margin = HalfWidth + 110.0;
            return Bounds.Max.Z + 3.0 >= FMath::Min(A.Z, B.Z) &&
                Bounds.Max.X >= FMath::Min(A.X, B.X) - Margin && Bounds.Min.X <= FMath::Max(A.X, B.X) + Margin &&
                Bounds.Max.Y >= FMath::Min(A.Y, B.Y) - Margin && Bounds.Min.Y <= FMath::Max(A.Y, B.Y) + Margin;
        };
        for (int32 Index = 1; Index < Route.Samples.Num(); ++Index)
        {
            const auto& A = Route.Samples[Index - 1];
            const auto& B = Route.Samples[Index];
            if (OverlapsSegment(A.Center, B.Center, FMath::Max(A.HalfWidth, B.HalfWidth)))
            {
                return true;
            }
        }
        const auto& End = Route.Samples.Last();
        return OverlapsSegment(End.Center, End.Center + End.Tangent.GetSafeNormal2D() * FCarDriveRoute::ParkingApronCm, End.HalfWidth);
    };
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
    {
        if (It->IsHidden() || *It == Scenery)
        {
            continue;
        }
        for (auto* Component : TInlineComponentArray<UStaticMeshComponent*>(*It))
        {
            const UStaticMesh* Mesh = Component->GetStaticMesh();
            if (!Mesh || !Component->IsVisible())
            {
                continue;
            }
            // Mobile copies of the showroom scenery live alongside the optimized vehicle meshes.
            const FString Path = Mesh->GetPathName();
            if (!Path.Contains(TEXT("/SaltFlats/")) &&
                !Path.StartsWith(TEXT("/Game/CarConfigurator/VRMeshes/SM_BGMountain_")) &&
                !Path.StartsWith(TEXT("/Game/CarConfigurator/VRMeshes/SM_SaltFlatCracks_")))
            {
                continue;
            }
            const FBox LocalBounds = Mesh->GetBoundingBox();
            if (auto* Batch = Cast<UInstancedStaticMeshComponent>(Component))
            {
                bool bChanged = false;
                for (int32 Index = 0; Index < Batch->GetInstanceCount(); ++Index)
                {
                    FTransform Pose;
                    if (Batch->GetInstanceTransform(Index, Pose, true) && OccupiesRoad(LocalBounds.TransformBy(Pose)))
                    {
                        HiddenBackdropInstances.Add({Batch, Index, Pose});
                        Pose.SetScale3D(FVector::ZeroVector);
                        Batch->UpdateInstanceTransform(Index, Pose, true, false, true);
                        bChanged = true;
                    }
                }
                if (bChanged)
                {
                    Batch->MarkRenderStateDirty();
                }
            }
            else if (OccupiesRoad(LocalBounds.TransformBy(Component->GetComponentTransform())))
            {
                HiddenBackdrop.Add(Component);
                Component->SetVisibility(false);
            }
        }
    }
}

void UCarDriveMap::RestoreRoadBackdrop()
{
    for (const auto& Part : HiddenBackdrop)
    {
        if (auto* Mesh = Part.Get())
        {
            Mesh->SetVisibility(true);
        }
    }
    HiddenBackdrop.Reset();
    TSet<UInstancedStaticMeshComponent*> Changed;
    for (const auto& Instance : HiddenBackdropInstances)
    {
        if (auto* Mesh = Instance.Component.Get())
        {
            Mesh->UpdateInstanceTransform(Instance.Index, Instance.Pose, true, false, true);
            Changed.Add(Mesh);
        }
    }
    HiddenBackdropInstances.Reset();
    for (auto* Mesh : Changed)
    {
        Mesh->MarkRenderStateDirty();
    }
}

TStatId UCarDriveMap::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UCarDriveMap, STATGROUP_Tickables);
}

bool UCarDriveMap::IsTickable() const
{
    return Super::IsTickable() && bSceneVisible && TrafficMeshes.Num() == TrafficKindCount && TrafficPlayer.IsValid();
}

void UCarDriveMap::StartTraffic()
{
    static_assert(UE_ARRAY_COUNT(TrafficStyles) == TrafficKindCount);
    UStaticMesh* Meshes[TrafficKindCount] = {};
    for (int32 Kind = 0; Kind < TrafficKindCount; ++Kind)
    {
        const TCHAR* Name = TrafficStyles[Kind].Mesh;
        const FString Path = FString::Printf(TEXT("/Game/CarConfigurator/VRWeather/Traffic/%s.%s"), Name, Name);
        Meshes[Kind] = LoadObject<UStaticMesh>(nullptr, *Path);
        if (!Meshes[Kind])
        {
            UE_LOG(LogTemp, Error, TEXT("CarDriveMap traffic mesh unavailable %s"), Name);
            return;
        }
    }
    for (int32 Kind = 0; Kind < TrafficKindCount; ++Kind)
    {
        auto* Mesh = NewObject<UInstancedStaticMeshComponent>(Scenery);
        Mesh->SetupAttachment(Scenery->GetRootComponent());
        Mesh->SetStaticMesh(Meshes[Kind]);
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCastShadow(false);
        Mesh->InstancingRandomSeed = 1243 + Kind * 615;
        TrafficTransforms[Kind].Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), TrafficPoolSize);
        Mesh->AddInstances(TrafficTransforms[Kind], false, false, false);
        Mesh->RegisterComponent();
        TrafficMeshes.Add(Mesh);
    }
    UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
    UMaterialInterface* Contact = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/Traffic/M_RoadTrafficContact.M_RoadTrafficContact"));
    if (Plane && Contact)
    {
        TrafficShadows = NewObject<UInstancedStaticMeshComponent>(Scenery, TEXT("TrafficContactShadows"));
        TrafficShadows->SetupAttachment(Scenery->GetRootComponent());
        TrafficShadows->SetStaticMesh(Plane);
        TrafficShadows->SetMaterial(0, Contact);
        TrafficShadows->SetMobility(EComponentMobility::Movable);
        TrafficShadows->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        TrafficShadows->SetCanEverAffectNavigation(false);
        TrafficShadows->SetCastShadow(false);
        TrafficShadows->SetVisibleInRayTracing(false);
        TrafficShadowTransforms.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), TrafficKindCount * TrafficPoolSize);
        TrafficShadows->AddInstances(TrafficShadowTransforms, false, false, false);
        TrafficShadows->RegisterComponent();
    }

    auto* Motor = LoadObject<USoundCue>(nullptr, TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Veh_Car_Audi_A5_2013_Engine_Idle_Loop_01_Cue.Veh_Car_Audi_A5_2013_Engine_Idle_Loop_01_Cue"));
    if (Motor)
    {
        for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
        {
            auto* Audio = NewObject<UAudioComponent>(Scenery);
            Audio->SetupAttachment(Scenery->GetRootComponent());
            Audio->bAutoActivate = false;
            Audio->bOverrideAttenuation = true;
            Audio->AttenuationOverrides.bSpatialize = true;
            Audio->AttenuationOverrides.bAttenuate = true;
            Audio->AttenuationOverrides.AttenuationShapeExtents.X = 450.f;
            Audio->AttenuationOverrides.FalloffDistance = 4000.f;
            Audio->SetSound(Motor);
            Audio->RegisterComponent();
            LaneAudio.Add(Audio);
        }
    }
    TrafficHornWave = LoadObject<USoundBase>(nullptr,
        TEXT("/Game/CarConfigurator/Shared/Audio/waves/Veh_Car_Audi_A5_2013_Horn_Short_01.Veh_Car_Audi_A5_2013_Horn_Short_01"));
    if (!TrafficHornWave)
    {
        TrafficHornWave = LoadObject<USoundBase>(nullptr,
            TEXT("/Game/CarConfigurator/Shared/Audio/Sounds/Horn_Short_01_Cue.Horn_Short_01_Cue"));
    }
    TrafficHornAttenuation = NewObject<USoundAttenuation>(Scenery);
    TrafficHornAttenuation->Attenuation.bAttenuate = true;
    TrafficHornAttenuation->Attenuation.bSpatialize = true;
    TrafficHornAttenuation->Attenuation.AttenuationShapeExtents = FVector(700.0f, 0.0f, 0.0f);
    TrafficHornAttenuation->Attenuation.FalloffDistance = 6500.0f;

    UStaticMesh* FlashPlane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
    UMaterialInterface* FlashMat = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/M_PicoHeadlightGlow.M_PicoHeadlightGlow"));
    if (!FlashMat)
    {
        FlashMat = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/CarConfigurator/VRWeather/Traffic/M_RoadTrafficHeadlamp.M_RoadTrafficHeadlamp"));
    }
    if (FlashPlane && FlashMat)
    {
        for (int32 Side = 0; Side < 2; ++Side)
        {
            auto* Glow = NewObject<UStaticMeshComponent>(Scenery);
            Glow->SetupAttachment(Scenery->GetRootComponent());
            Glow->SetMobility(EComponentMobility::Movable);
            Glow->SetStaticMesh(FlashPlane);
            Glow->SetMaterial(0, FlashMat);
            Glow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Glow->SetCanEverAffectNavigation(false);
            Glow->SetCastShadow(false);
            Glow->SetVisibility(false);
            Glow->RegisterComponent();
            OncomingFlashGlows.Add(Glow);
        }
    }
    ClearDamagedTrafficEffects();
    bOncomingWarning = false;
    bOncomingImpactPending = false;
    PendingOncomingImpactSpeedKph = 0.0f;
    OncomingWarningGapCm = TNumericLimits<double>::Max();
    NextOncomingHornTime = 0.0;
    OncomingFlashTimer = 0.0f;
    ResetTrafficFlow();
    UE_LOG(LogTemp, Display, TEXT("CarDriveMap traffic ready inner=%d outer=%d types=%d pool_per_type=%d"),
        TrafficLanes[0].Num(), TrafficLanes[1].Num(), TrafficMeshes.Num(), TrafficPoolSize);
}

void UCarDriveMap::ResetTrafficFlow()
{
    if (TrafficMeshes.Num() != TrafficKindCount)
    {
        return;
    }
#if !UE_BUILD_SHIPPING
    bInspectTraffic = false;
#endif
    FRandomStream Random(1621 + static_cast<int32>(Selected));
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        TrafficLanes[Lane].Reset();
        const double Spacing = Lane == 0 ? 11800.0 : 9650.0;
        const double First = FCarDriveRoute::StagingCm + (Lane == 0 ? 6400.0 : 11300.0);
        const float MapSpeed = Selected == ECarDriveMap::SaltLake ? 1.10f : (Selected == ECarDriveMap::Mountain ? 1.0f : .86f);
        const int32 Pattern[][7] = {{0, 0, 1, 0, 2, 0, 1}, {1, 2, 0, 1, 2, 1, 0}};
        int32 Sequence = 0;
        for (double Distance = First - Spacing; Distance < Route.Length() - 700.0; Distance += Spacing)
        {
            const int32 Kind = Pattern[Lane][Sequence++ % UE_ARRAY_COUNT(Pattern[Lane])];
            const float Cruise = (Lane == 0 ? 1730.0f : 1510.0f) * MapSpeed * TrafficStyles[Kind].SpeedFactor * Random.FRandRange(.92f, 1.09f);
            TrafficLanes[Lane].Add({Distance, Cruise, Cruise, INDEX_NONE, Kind});
        }
    }
    ClearDamagedTrafficEffects();
    bOncomingWarning = false;
    bOncomingImpactPending = false;
    PendingOncomingImpactSpeedKph = 0.0f;
    OncomingWarningGapCm = TNumericLimits<double>::Max();
    NextOncomingHornTime = 0.0;
    OncomingFlashTimer = 0.0f;
    for (UStaticMeshComponent* Glow : OncomingFlashGlows)
    {
        if (Glow) { Glow->SetVisibility(false); }
    }
    DrawTraffic(FCarDriveRoute::StagingCm);
}

void UCarDriveMap::StopTraffic()
{
    for (const auto& Audio : LaneAudio) { Audio->DestroyComponent(); }
    LaneAudio.Reset();
    for (const auto& Glow : OncomingFlashGlows)
    {
        if (Glow) { Glow->DestroyComponent(); }
    }
    OncomingFlashGlows.Reset();
    for (const auto& Puff : CrashSmokePuffs)
    {
        if (Puff) { Puff->DestroyComponent(); }
    }
    CrashSmokePuffs.Reset();
    SmokePuffTexture = nullptr;
    if (CrashDebrisMesh)
    {
        CrashDebrisMesh->DestroyComponent();
        CrashDebrisMesh = nullptr;
    }
    bDamagedCarActive = false;
    DamagedCarLane = INDEX_NONE;
    DamagedCarSlot = INDEX_NONE;
    DamagedCarTimer = 0.0f;
    TrafficHornWave = nullptr;
    TrafficHornAttenuation = nullptr;
    ClearDamagedTrafficEffects();
    bOncomingWarning = false;
    bOncomingImpactPending = false;
    PendingOncomingImpactSpeedKph = 0.0f;
    OncomingWarningGapCm = TNumericLimits<double>::Max();
    NextOncomingHornTime = 0.0;
    OncomingFlashTimer = 0.0f;
    TrafficMeshes.Reset();
    TrafficShadows = nullptr;
    TrafficShadowTransforms.Reset();
    for (auto& Lane : TrafficLanes)
    {
        Lane.Reset();
    }
    for (auto& Transforms : TrafficTransforms)
    {
        Transforms.Reset();
    }
    VisibleTraffic[0] = VisibleTraffic[1] = 0;
    bSceneVisible = false;
#if !UE_BUILD_SHIPPING
    bInspectTraffic = false;
#endif
}

void UCarDriveMap::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (!IsTickable())
    {
        return;
    }
#if !UE_BUILD_SHIPPING
    if (bInspectTraffic)
    {
        return;
    }
#endif
    const float Step = FMath::Min(DeltaTime, .08f);
    const FTrafficBox PlayerBox = PlayerTrafficBox(TrafficPlayer->GetActorTransform());
    const auto Player = Route.Project(PlayerBox.Center);
    const FVector PlayerRoadForward = Player.Tangent.GetSafeNormal2D();
    const double PlayerLength = PlayerBox.ExtentAlong(PlayerRoadForward);
    const double PlayerWidth = PlayerBox.ExtentAlong(RightOf(PlayerRoadForward));
    const double Length = Route.Length();
    bool bThreatFound = false;
    double ClosestThreatGap = TNumericLimits<double>::Max();
    double ThreatDistance = 0.0;
    int32 ThreatLane = 0;
    int32 ThreatKind = 0;
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        auto& Cars = TrafficLanes[Lane];
        for (int32 Index = Cars.Num() - 1; Index >= 0; --Index)
        {
            auto& Car = Cars[Index];
            const auto& Lead = Index > 0 ? Cars[Index - 1] : Cars.Last();
            const auto& Style = TrafficStyles[Car.Kind];
            const double LeadDistance = Lead.Distance - (Index == 0 ? Length : 0.0);
            double BumperGap = Car.Distance - LeadDistance - Style.HalfLength - TrafficStyles[Lead.Kind].HalfLength;
            const bool bInOncomingLane = Car.Distance >= Player.Distance - PlayerLength &&
                FMath::Abs(Player.SignedOffset - OncomingLane(Lane)) < PlayerWidth + Style.HalfWidth + 12.0 &&
                FMath::Abs(PlayerBox.Center.Z - Player.Height) < 200.0;
            if (bInOncomingLane)
            {
                const double GapToPlayer = Car.Distance - Player.Distance - Style.HalfLength - PlayerLength;
                BumperGap = FMath::Min(BumperGap, GapToPlayer);
                if (GapToPlayer <= 115.0 && GapToPlayer >= -180.0 && Car.Speed > 240.0f)
                {
                    bOncomingImpactPending = true;
                    PendingOncomingImpactSpeedKph = FMath::Max(PendingOncomingImpactSpeedKph, Car.Speed * 0.036f);
                    Car.Speed = 0.0f;
                }
                if (GapToPlayer >= -120.0 && GapToPlayer < 8800.0 && GapToPlayer < ClosestThreatGap)
                {
                    bThreatFound = true;
                    ClosestThreatGap = GapToPlayer;
                    ThreatDistance = Car.Distance;
                    ThreatLane = Lane;
                    ThreatKind = Car.Kind;
                }
            }
            const float RoadLimit = Route.GetSpeedLimitKph(Car.Distance) / .036f;
            const float Target = FMath::Clamp(static_cast<float>((BumperGap - 280.0) * .48), 0.0f, FMath::Min(Car.Cruise, RoadLimit));
            Car.Speed = FMath::FInterpConstantTo(Car.Speed, Target, Step, Target < Car.Speed ? 520.0f : 235.0f);
            Car.Distance -= FMath::Min(Car.Speed * Step, FMath::Max(0.0, BumperGap - 95.0));
        }
        // Loop cars onto the far approach after they pass the staging end.
        while (!Cars.IsEmpty() && Cars[0].Distance < 0.0)
        {
            auto Passed = Cars[0];
            Cars.RemoveAt(0, EAllowShrinking::No);
            Passed.Distance += Length;
            Passed.Slot = INDEX_NONE;
            Cars.Add(Passed);
        }
    }
    bOncomingWarning = bThreatFound;
    OncomingWarningGapCm = bThreatFound ? FMath::Max(0.0, ClosestThreatGap) : TNumericLimits<double>::Max();
    const FTransform ThreatPose = bThreatFound ? TrafficPose(ThreatDistance, ThreatLane, ThreatKind) : FTransform::Identity;
    if (!bDamagedCarActive)
    {
        UpdateOncomingWarningVisuals(Step, bThreatFound, ThreatPose, ThreatKind);
    }
    else
    {
        UpdateDamagedTrafficVisuals(Step);
    }
    DrawTraffic(Player.Distance);
    UpdateTrafficAudio();
}

void UCarDriveMap::UpdateOncomingWarningVisuals(float Step, bool bHasThreat, const FTransform& ThreatPose, int32 ThreatKind)
{
    if (!bHasThreat)
    {
        OncomingFlashTimer = 0.0f;
        for (UStaticMeshComponent* Glow : OncomingFlashGlows)
        {
            if (Glow && Glow->IsVisible())
            {
                Glow->SetVisibility(false);
            }
        }
        return;
    }

    OncomingFlashTimer += Step;
    // Double-flash high-beam warning cadence (~0.9s cycle: flash-pause-flash-rest).
    const float Phase = FMath::Fmod(OncomingFlashTimer, 0.90f);
    const bool bFlashOn = (Phase < 0.14f) || (Phase >= 0.24f && Phase < 0.38f);
    const FTrafficStyle& Style = TrafficStyles[FMath::Clamp(ThreatKind, 0, TrafficKindCount - 1)];
    const FVector Ahead = ThreatPose.GetUnitAxis(EAxis::X).GetSafeNormal();
    const FVector SideAxis = RightOf(Ahead);
    const FQuat Facing = FRotationMatrix::MakeFromZY(Ahead, FVector::UpVector).ToQuat();
    const double LampZ = ThreatKind == 2 ? 102.0 : 74.0;
    const double LampSide = Style.HalfWidth * 0.66;
    const double LampFront = Style.HalfLength + 8.0;
    for (int32 Side = 0; Side < OncomingFlashGlows.Num(); ++Side)
    {
        if (UStaticMeshComponent* Glow = OncomingFlashGlows[Side].Get())
        {
            Glow->SetVisibility(bFlashOn);
            if (bFlashOn)
            {
                const double Sign = Side == 0 ? -1.0 : 1.0;
                const FVector Pos = ThreatPose.GetLocation() + Ahead * LampFront + SideAxis * (Sign * LampSide) + FVector(0.0, 0.0, LampZ);
                Glow->SetWorldLocationAndRotation(Pos, Facing);
                Glow->SetWorldScale3D(FVector(0.55, 0.32, 1.0));
            }
        }
    }

    const double Now = GetWorld()->GetTimeSeconds();
    if (TrafficHornWave && TrafficHornAttenuation && Now >= NextOncomingHornTime)
    {
        const FVector HornPos = ThreatPose.GetLocation() + Ahead * Style.HalfLength + FVector(0.0, 0.0, 80.0);
        const float Pitch = ThreatKind == 2 ? 0.68f : (ThreatKind == 1 ? 0.94f : 1.12f);
        UGameplayStatics::PlaySoundAtLocation(this, TrafficHornWave, HornPos, 0.85f, Pitch, 0.0f, TrafficHornAttenuation);
        NextOncomingHornTime = Now + (OncomingWarningGapCm < 1400.0 ? 1.85 : 2.55);
    }
}

bool UCarDriveMap::ConsumeOncomingImpact(float& OutClosingSpeedKph)
{
    const bool bImpact = bOncomingImpactPending;
    OutClosingSpeedKph = PendingOncomingImpactSpeedKph;
    bOncomingImpactPending = false;
    PendingOncomingImpactSpeedKph = 0.0f;
    return bImpact;
}

float UCarDriveMap::EstimateTrafficHitSpeedKph(const FVector& PlayerLocation, float PlayerSpeedCmPerSec) const
{
    float ClosingKph = FMath::Abs(PlayerSpeedCmPerSec) * 0.036f;
    if (Route.Samples.IsEmpty())
    {
        return ClosingKph;
    }
    const auto Player = Route.Project(PlayerLocation);
    double BestDist = 1400.0;
    float NearestOtherKph = 0.0f;
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        for (const FTrafficCar& Car : TrafficLanes[Lane])
        {
            const double D = FMath::Abs(Car.Distance - Player.Distance);
            if (D < BestDist)
            {
                BestDist = D;
                NearestOtherKph = Car.Speed * 0.036f;
            }
        }
    }
    return ClosingKph + NearestOtherKph;
}

void UCarDriveMap::TriggerDamagedTrafficCar(const FVector& PlayerLocation, bool bSevere)
{
    if (!Scenery || Route.Samples.IsEmpty())
    {
        return;
    }
    ClearDamagedTrafficEffects();
    const auto Player = Route.Project(PlayerLocation);
    double BestGap = 2400.0;
    int32 BestLane = INDEX_NONE;
    int32 BestIndex = INDEX_NONE;
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        const auto& Cars = TrafficLanes[Lane];
        for (int32 Index = 0; Index < Cars.Num(); ++Index)
        {
            const double Delta = FMath::Abs(Cars[Index].Distance - Player.Distance);
            if (Delta < BestGap)
            {
                BestGap = Delta;
                BestLane = Lane;
                BestIndex = Index;
            }
        }
    }
    if (BestLane == INDEX_NONE || !TrafficLanes[BestLane].IsValidIndex(BestIndex))
    {
        return;
    }

    FTrafficCar& HitCar = TrafficLanes[BestLane][BestIndex];
    HitCar.Speed = 0.0f;
    if (!bSevere)
    {
        return;
    }

    bDamagedCarActive = true;
    DamagedCarLane = BestLane;
    DamagedCarSlot = HitCar.Slot;
    DamagedCarDistance = HitCar.Distance;
    DamagedCarKind = HitCar.Kind;
    DamagedCarYawSign = Player.SignedOffset >= OncomingLane(BestLane) ? -1.0f : 1.0f;
    DamagedCarTimer = 0.0f;

    const FTrafficStyle& Style = TrafficStyles[FMath::Clamp(DamagedCarKind, 0, TrafficKindCount - 1)];
    FTransform Pose = TrafficPose(DamagedCarDistance, DamagedCarLane, DamagedCarKind);
    const FQuat ImpactTwist = FQuat(FVector::UpVector, FMath::DegreesToRadians(DamagedCarYawSign * 14.5f)) *
        FQuat(Pose.GetUnitAxis(EAxis::Y), FMath::DegreesToRadians(-4.2f));
    Pose.SetRotation(ImpactTwist * Pose.GetRotation());
    Pose.AddToTranslation(FVector(0.0, 0.0, -6.0));
    DamagedCarVisualPose = Pose;

    const FVector Ahead = Pose.GetUnitAxis(EAxis::X).GetSafeNormal();
    const FVector SideAxis = RightOf(Ahead);
    DamagedHoodOrigin = Pose.GetLocation() + Ahead * (Style.HalfLength * 0.72) + FVector(0.0, 0.0, DamagedCarKind == 2 ? 118.0 : 88.0);

    // Build procedural soft smoke puff texture once.
    if (!SmokePuffTexture)
    {
        constexpr int32 TexSize = 128;
        SmokePuffTexture = UTexture2D::CreateTransient(TexSize, TexSize, PF_B8G8R8A8);
        if (SmokePuffTexture)
        {
            SmokePuffTexture->SRGB = true;
            SmokePuffTexture->Filter = TF_Bilinear;
            FTexture2DMipMap& Mip = SmokePuffTexture->GetPlatformData()->Mips[0];
            uint8* Pixels = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
            for (int32 Y = 0; Y < TexSize; ++Y)
            {
                for (int32 X = 0; X < TexSize; ++X)
                {
                    const float U = (X + 0.5f) / TexSize * 2.0f - 1.0f;
                    const float V = (Y + 0.5f) / TexSize * 2.0f - 1.0f;
                    const float R = FMath::Sqrt(U * U + V * V);
                    // Multi-lobe soft cloud shape for realistic steam/smoke puff
                    const float Lobe = 0.14f * FMath::Sin(U * 4.5f + 0.8f) * FMath::Cos(V * 4.2f - 0.5f)
                        + 0.08f * FMath::Cos((U - V) * 6.0f);
                    const float Soft = FMath::Clamp(1.0f - (R + Lobe), 0.0f, 1.0f);
                    const float Alpha = FMath::Pow(Soft, 1.85f) * 0.72f;
                    const uint8 Shade = static_cast<uint8>(FMath::Clamp(195.0f + Soft * 45.0f, 0.0f, 255.0f));
                    const int32 Idx = (Y * TexSize + X) * 4;
                    Pixels[Idx + 0] = Shade;
                    Pixels[Idx + 1] = Shade;
                    Pixels[Idx + 2] = Shade;
                    Pixels[Idx + 3] = static_cast<uint8>(Alpha * 255.0f);
                }
            }
            Mip.BulkData.Unlock();
            SmokePuffTexture->UpdateResource();
        }
    }

    if (SmokePuffTexture && CrashSmokePuffs.IsEmpty())
    {
        for (int32 Index = 0; Index < 8; ++Index)
        {
            auto* Puff = NewObject<UWidgetComponent>(Scenery);
            Puff->SetupAttachment(Scenery->GetRootComponent());
            Puff->SetWidgetSpace(EWidgetSpace::World);
            Puff->SetDrawSize(FVector2D(128, 128));
            Puff->SetBlendMode(EWidgetBlendMode::Transparent);
            Puff->SetBackgroundColor(FLinearColor::Transparent);
            Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Puff->SetCastShadow(false);
            Puff->SetWindowFocusable(false);
            Puff->SetManuallyRedraw(true);
            const auto Brush = MakeShared<FSlateImageBrush>(SmokePuffTexture.Get(), FVector2D(128, 128));
            Puff->SetSlateWidget(SNew(SImage).Image_Lambda([Brush]() -> const FSlateBrush* { return &Brush.Get(); }));
            Puff->SetVisibility(false);
            Puff->RegisterComponent();
            Puff->RequestRedraw();
            CrashSmokePuffs.Add(Puff);
        }
    }

    // Scatter bumper/glass debris shards between the collided front bumpers.
    if (!CrashDebrisMesh)
    {
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
        if (Cube && Base)
        {
            CrashDebrisMesh = NewObject<UInstancedStaticMeshComponent>(Scenery, TEXT("CrashDebris"));
            CrashDebrisMesh->SetupAttachment(Scenery->GetRootComponent());
            CrashDebrisMesh->SetStaticMesh(Cube);
            CrashDebrisMesh->SetMobility(EComponentMobility::Movable);
            CrashDebrisMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            CrashDebrisMesh->SetCastShadow(false);
            auto* Mat = UMaterialInstanceDynamic::Create(Base, CrashDebrisMesh);
            Mat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.08f, 0.09f, 0.10f));
            CrashDebrisMesh->SetMaterial(0, Mat);
            CrashDebrisMesh->RegisterComponent();
        }
    }
    if (CrashDebrisMesh)
    {
        CrashDebrisMesh->ClearInstances();
        const FVector ImpactGround = Pose.GetLocation() + Ahead * (Style.HalfLength + 35.0);
        const double RoadZ = Route.Project(ImpactGround).Height + 1.8;
        FRandomStream Rand(9317 + BestIndex * 31);
        TArray<FTransform> Shards;
        for (int32 Index = 0; Index < 14; ++Index)
        {
            const double ForwardJitter = Rand.FRandRange(-75.0, 145.0);
            const double SideJitter = Rand.FRandRange(-135.0, 135.0);
            FVector ShardPos = ImpactGround + Ahead * ForwardJitter + SideAxis * SideJitter;
            ShardPos.Z = RoadZ;
            const FQuat ShardRot = FRotator(Rand.FRandRange(-8.0f, 8.0f), Rand.FRandRange(0.0f, 360.0f), Rand.FRandRange(-8.0f, 8.0f)).Quaternion();
            const FVector ShardScale(Rand.FRandRange(0.05f, 0.22f), Rand.FRandRange(0.04f, 0.14f), Rand.FRandRange(0.008f, 0.025f));
            Shards.Emplace(ShardRot, ShardPos, ShardScale);
        }
        CrashDebrisMesh->AddInstances(Shards, false, true, false);
        CrashDebrisMesh->SetVisibility(true);
    }

    UpdateDamagedTrafficVisuals(0.016f);
    DrawTraffic(Player.Distance);
    UE_LOG(LogTemp, Display, TEXT("CarDriveMap damaged traffic lane=%d kind=%d severe=%d"), DamagedCarLane, DamagedCarKind, bSevere);
}

void UCarDriveMap::UpdateDamagedTrafficVisuals(float Step)
{
    if (!bDamagedCarActive)
    {
        return;
    }
    DamagedCarTimer += Step;

    // Broken headlamp effect: one lamp dead, the other flickering erratically with fault cadence.
    const FTrafficStyle& Style = TrafficStyles[FMath::Clamp(DamagedCarKind, 0, TrafficKindCount - 1)];
    const FVector Ahead = DamagedCarVisualPose.GetUnitAxis(EAxis::X).GetSafeNormal();
    const FVector SideAxis = RightOf(Ahead);
    const FQuat Facing = FRotationMatrix::MakeFromZY(Ahead, FVector::UpVector).ToQuat();
    const double LampZ = DamagedCarKind == 2 ? 102.0 : 74.0;
    const double LampSide = Style.HalfWidth * 0.66;
    const double LampFront = Style.HalfLength + 8.0;
    const float FaultPhase = FMath::Fmod(DamagedCarTimer, 1.35f);
    const bool bFaultFlicker = (FaultPhase < 0.09f) || (FaultPhase > 0.18f && FaultPhase < 0.25f) ||
        (FaultPhase > 0.55f && FaultPhase < 0.92f);
    for (int32 Side = 0; Side < OncomingFlashGlows.Num(); ++Side)
    {
        if (UStaticMeshComponent* Glow = OncomingFlashGlows[Side].Get())
        {
            const bool bShow = (Side == 1) && bFaultFlicker;
            Glow->SetVisibility(bShow);
            if (bShow)
            {
                const FVector Pos = DamagedCarVisualPose.GetLocation() + Ahead * LampFront + SideAxis * LampSide + FVector(0.0, 0.0, LampZ);
                Glow->SetWorldLocationAndRotation(Pos, Facing);
                Glow->SetWorldScale3D(FVector(0.46, 0.26, 1.0));
            }
        }
    }

    // Animate rising hood steam/smoke puffs facing the player.
    FVector ViewerPos = DamagedHoodOrigin + Ahead * 450.0 + FVector(0.0, 0.0, 40.0);
    if (const AActor* PlayerActor = TrafficPlayer.Get())
    {
        ViewerPos = PlayerActor->GetActorLocation() + FVector(0.0, 0.0, 110.0);
    }
    for (int32 Index = 0; Index < CrashSmokePuffs.Num(); ++Index)
    {
        if (UWidgetComponent* Puff = CrashSmokePuffs[Index].Get())
        {
            constexpr float CycleSec = 2.8f;
            const float Life = FMath::Fmod(DamagedCarTimer + Index * (CycleSec / FMath::Max(1, CrashSmokePuffs.Num())), CycleSec) / CycleSec;
            const float DriftSide = FMath::Sin(DamagedCarTimer * 1.4f + Index * 1.7f) * (18.0f + Life * 48.0f);
            const float DriftAhead = FMath::Cos(Index * 2.1f) * (14.0f + Life * 22.0f);
            const FVector Pos = DamagedHoodOrigin + SideAxis * DriftSide + Ahead * DriftAhead + FVector(0.0, 0.0, Life * 185.0);
            const float Scale = FMath::Lerp(0.42f, 1.55f, Life);
            const float Alpha = FMath::Sin(Life * UE_PI) * 0.78f;
            Puff->SetWorldLocationAndRotation(Pos, (ViewerPos - Pos).Rotation());
            Puff->SetWorldScale3D(FVector(Scale));
            Puff->SetTintColorAndOpacity(FLinearColor(0.86f, 0.88f, 0.90f, Alpha));
            if (!Puff->IsVisible())
            {
                Puff->SetVisibility(true);
            }
        }
    }
}

void UCarDriveMap::ClearDamagedTrafficEffects()
{
    bDamagedCarActive = false;
    DamagedCarLane = INDEX_NONE;
    DamagedCarSlot = INDEX_NONE;
    DamagedCarTimer = 0.0f;
    for (UWidgetComponent* Puff : CrashSmokePuffs)
    {
        if (Puff) { Puff->SetVisibility(false); }
    }
    if (CrashDebrisMesh)
    {
        CrashDebrisMesh->SetVisibility(false);
        CrashDebrisMesh->ClearInstances();
    }
}

TOptional<FTransform> UCarDriveMap::ComputeSafeLanePose(const FVector& CurrentLocation) const
{
    if (Route.Samples.IsEmpty())
    {
        return {};
    }
    const FCarRoadProjection Projected = Route.Project(CurrentLocation);
    const double SafeDistance = FMath::Clamp(Projected.Distance, FCarDriveRoute::StagingCm, FMath::Max(FCarDriveRoute::StagingCm, Route.Length() - 350.0));
    const FCarRoadSample Row = Route.Sample(SafeDistance);
    const FVector Forward = Row.Tangent.GetSafeNormal2D();
    const double Grade = Row.Tangent.Z / FMath::Max(1.0, Row.Tangent.Size2D());
    FVector Position = SurfacePosition(Row, FCarDriveRoute::PlayerLaneCm);
    Position.Z += FCarDriveRoute::BodyHeightCm;
    const FQuat Rotation = FRotationMatrix::MakeFromXZ(-Forward - FVector::UpVector * Grade, FVector::UpVector).ToQuat();
    return FTransform(Rotation, Position);
}

void UCarDriveMap::ClearTrafficAround(double PlayerDistance, double ClearAheadCm, double ClearBehindCm)
{
    if (Route.Samples.IsEmpty())
    {
        return;
    }
    const double Length = Route.Length();
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        auto& Cars = TrafficLanes[Lane];
        for (FTrafficCar& Car : Cars)
        {
            const double Delta = Car.Distance - PlayerDistance;
            if (Delta >= -ClearBehindCm && Delta <= ClearAheadCm)
            {
                Car.Distance = PlayerDistance + ClearAheadCm + 2400.0 + (Car.Distance - (PlayerDistance - ClearBehindCm)) * 0.5;
                if (Car.Distance >= Length)
                {
                    Car.Distance = FMath::Fmod(Car.Distance, Length);
                }
                Car.Speed = Car.Cruise;
                Car.Slot = INDEX_NONE;
            }
        }
        Cars.Sort([](const FTrafficCar& A, const FTrafficCar& B) { return A.Distance < B.Distance; });
    }
    ClearDamagedTrafficEffects();
    bOncomingWarning = false;
    bOncomingImpactPending = false;
    PendingOncomingImpactSpeedKph = 0.0f;
    OncomingWarningGapCm = TNumericLimits<double>::Max();
    OncomingFlashTimer = 0.0f;
    for (UStaticMeshComponent* Glow : OncomingFlashGlows)
    {
        if (Glow)
        {
            Glow->SetVisibility(false);
        }
    }
    DrawTraffic(PlayerDistance);
}

void UCarDriveMap::UpdateTrafficAudio()
{
    auto* Player = GetWorld()->GetFirstPlayerController();
    if (!Player || LaneAudio.IsEmpty()) { return; }
    FVector Listener, Forward, Right;
    Player->GetAudioListenerPosition(Listener, Forward, Right);
    const double At = Route.Project(Listener).Distance;
    for (int32 Lane = 0; Lane < LaneAudio.Num(); ++Lane)
    {
        auto* Audio = LaneAudio[Lane].Get();
        const auto& Cars = TrafficLanes[Lane];
        const int32 Ahead = Algo::LowerBoundBy(Cars, At, &FTrafficCar::Distance);
        double Nearest = 4450.;
        const FTrafficCar* Source = nullptr;
        FVector Position = FVector::ZeroVector;
        for (int32 Index = FMath::Max(0, Ahead - 1); Index < FMath::Min(Ahead + 1, Cars.Num()); ++Index)
        {
            const auto& Car = Cars[Index];
            if (FMath::Abs(Car.Distance - At) > 4600.) { continue; }
            const FVector Center = TrafficPose(Car.Distance, Lane, Car.Kind).GetLocation() + FVector(0, 0, 65);
            const double Distance = FVector::Distance(Center, Listener);
            if (Distance < Nearest) { Nearest = Distance; Position = Center; Source = &Car; }
        }
        if (!Source)
        {
            if (Audio->IsPlaying()) { Audio->Stop(); }
            continue;
        }
        Audio->SetWorldLocation(Position);
        const double Approach = FVector::DotProduct(Route.Sample(Source->Distance).Tangent, (Position - Listener).GetSafeNormal());
        const float BasePitch = Source->Kind == 2 ? .77f : 1.05f;
        Audio->SetPitchMultiplier(BasePitch + Source->Speed * .00017f + float(Approach) * .11f);
        Audio->SetVolumeMultiplier(Source->Kind == 2 ? .76f : .61f);
        if (!Audio->IsPlaying()) { Audio->Play(); }
    }
}

FTransform UCarDriveMap::TrafficPose(double Distance, int32 Lane, int32 Kind) const
{
    const FTrafficStyle& Style = TrafficStyles[Kind];
    const double Across = OncomingLane(Lane);
    const auto Row = Route.Sample(Distance);
    const FVector Front = SurfacePosition(Route.Sample(Distance - Style.FrontAxle), Across);
    const FVector Rear = SurfacePosition(Route.Sample(Distance - Style.RearAxle), Across);
    const FVector AxleDirection = (Front - Rear).GetSafeNormal(UE_SMALL_NUMBER, -Row.Tangent);
    const FQuat Facing = FRotationMatrix::MakeFromXZ(AxleDirection, FVector::UpVector).ToQuat();
    FVector Origin = SurfacePosition(Row, Across);
    double RequiredZ = TNumericLimits<double>::Lowest();
    const double Axles[] = {Style.FrontAxle, Style.RearAxle, Style.SecondRearAxle};
    const int32 Count = Style.SecondRearAxle == Style.RearAxle ? 2 : 3;
    for (int32 Axle = 0; Axle < Count; ++Axle)
    {
        for (double Side : {-Style.HalfTrack, Style.HalfTrack})
        {
            const FVector Contact = Facing.RotateVector(FVector(Axles[Axle], Side, 0));
            RequiredZ = FMath::Max(RequiredZ, Route.Project(Origin + Contact).Height - Contact.Z);
        }
    }
    Origin.Z = RequiredZ + ContactClearance;
    return FTransform(Facing, Origin);
}

void UCarDriveMap::DrawTraffic(double PlayerDistance)
{
    const FTransform Hidden(FQuat::Identity, Route.Sample(PlayerDistance).Center, FVector::ZeroVector);
    uint32 Used[TrafficKindCount] = {};
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        VisibleTraffic[Lane] = 0;
        for (auto& Car : TrafficLanes[Lane])
        {
            if (FMath::Abs(Car.Distance - PlayerDistance) > TrafficViewRange)
            {
                Car.Slot = INDEX_NONE;
            }
            if (Car.Slot != INDEX_NONE)
            {
                Used[Car.Kind] |= 1u << Car.Slot;
            }
        }
    }
    for (auto& Transforms : TrafficTransforms)
    {
        for (auto& Transform : Transforms)
        {
            Transform = Hidden;
        }
    }
    const FQuat AlignMesh = FRotator(0, -90, 0).Quaternion();
    for (auto& Shadow : TrafficShadowTransforms)
    {
        Shadow = Hidden;
    }
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        for (auto& Car : TrafficLanes[Lane])
        {
            if (FMath::Abs(Car.Distance - PlayerDistance) > TrafficViewRange)
            {
                continue;
            }
            if (Car.Slot == INDEX_NONE)
            {
                for (int32 Slot = 0; Slot < TrafficPoolSize; ++Slot)
                {
                    if ((Used[Car.Kind] & (1u << Slot)) == 0)
                    {
                        Used[Car.Kind] |= 1u << Slot;
                        Car.Slot = Slot;
                        break;
                    }
                }
            }
            if (Car.Slot != INDEX_NONE)
            {
                FTransform Pose = TrafficPose(Car.Distance, Lane, Car.Kind);
                if (bDamagedCarActive && Lane == DamagedCarLane && FMath::Abs(Car.Distance - DamagedCarDistance) < 60.0)
                {
                    Pose = DamagedCarVisualPose;
                }
                if (TrafficShadows)
                {
                    const auto& Style = TrafficStyles[Car.Kind];
                    const FVector ShadowCenter(Pose.GetLocation().X, Pose.GetLocation().Y, Route.Sample(Car.Distance).Center.Z + 2.4);
                    TrafficShadowTransforms[Car.Kind * TrafficPoolSize + Car.Slot] = FTransform(Pose.GetRotation(), ShadowCenter,
                        FVector((2 * Style.HalfLength + 84.0) / 100.0, (2 * Style.HalfWidth + 56.0) / 100.0, 1.0));
                }
                Pose.ConcatenateRotation(AlignMesh);
                TrafficTransforms[Car.Kind][Car.Slot] = Pose;
                ++VisibleTraffic[Lane];
            }
        }
    }
    for (int32 Kind = 0; Kind < TrafficKindCount; ++Kind)
    {
        auto* Mesh = TrafficMeshes[Kind].Get();
        Mesh->SetVisibility(Used[Kind] != 0);
        if (Used[Kind] != 0)
        {
            Mesh->BatchUpdateInstancesTransforms(0, TrafficTransforms[Kind], false, true, true);
        }
    }
    if (TrafficShadows)
    {
        TrafficShadows->BatchUpdateInstancesTransforms(0, TrafficShadowTransforms, false, true, true);
    }
}

bool UCarDriveMap::WouldHitTraffic(const FTransform& Before, const FTransform& After, const FCarRoadProjection& Road) const
{
    // Even a sideways chassis cannot reach the inner oncoming lane from the outside travel lane.
    if (!bSceneVisible || TrafficMeshes.IsEmpty() || Road.SignedOffset > 340.0)
    {
        return false;
    }
    const FTrafficBox NextBox = PlayerTrafficBox(After);
    const auto Center = Route.Project(NextBox.Center);
    const FTrafficBox PreviousBox = PlayerTrafficBox(Before);
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        if (FMath::Abs(Center.SignedOffset - OncomingLane(Lane)) >= NextBox.ExtentAlong(RightOf(Center.Tangent)) + 160.0)
        {
            continue;
        }
        const auto& Cars = TrafficLanes[Lane];
        const int32 First = Algo::LowerBoundBy(Cars, Center.Distance - 950.0, &FTrafficCar::Distance);
        for (int32 Index = First; Index < Cars.Num() && Cars[Index].Distance < Center.Distance + 950.0; ++Index)
        {
            const auto& Car = Cars[Index];
            const auto& Style = TrafficStyles[Car.Kind];
            const FTransform Pose = TrafficPose(Car.Distance, Lane, Car.Kind);
            const FVector Ahead = Pose.GetUnitAxis(EAxis::X).GetSafeNormal2D();
            const FTrafficBox Other{Pose.GetLocation(), Ahead, RightOf(Ahead), Style.HalfLength + 7.0, Style.HalfWidth + 6.0};
            const double Penetration = TrafficOverlap(NextBox, Other);
            if (Penetration > 0.0 && Penetration >= TrafficOverlap(PreviousBox, Other))
            {
                return true;
            }
        }
    }
    return false;
}

#if !UE_BUILD_SHIPPING
void UCarDriveMap::LogTrafficState() const
{
    if (TrafficMeshes.IsEmpty() || !TrafficPlayer.IsValid())
    {
        UE_LOG(LogTemp, Display, TEXT("CarDriveMap traffic state live=0"));
        return;
    }
    if (auto* Player = GetWorld()->GetFirstPlayerController())
    {
        FVector Listener, Forward, Right;
        Player->GetAudioListenerPosition(Listener, Forward, Right);
        for (int32 Lane = 0; Lane < LaneAudio.Num(); ++Lane)
        {
            const auto* Audio = LaneAudio[Lane].Get();
            const FVector Offset = Audio->GetComponentLocation() - Listener;
            UE_LOG(LogTemp, Display, TEXT("CarDriveMap traffic audio lane=%d playing=%d range_m=%.1f forward_m=%.1f pitch=%.2f"),
                Lane, Audio->IsPlaying(), Offset.Size() / 100., (Forward | Offset) / 100., Audio->PitchMultiplier);
        }
    }
    const double At = Route.Project(TrafficPlayer->GetActorLocation()).Distance;
    double NearestDistance[2] = {-1, -1};
    float NearestSpeed[2] = {};
    int32 Kinds[TrafficKindCount] = {};
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        const auto& Cars = TrafficLanes[Lane];
        for (const auto& Car : Cars)
        {
            if (Car.Slot != INDEX_NONE)
            {
                ++Kinds[Car.Kind];
            }
        }
        const int32 Ahead = Algo::LowerBoundBy(Cars, At, &FTrafficCar::Distance);
        if (Cars.IsValidIndex(Ahead))
        {
            NearestDistance[Lane] = (Cars[Ahead].Distance - At) / 100.0;
            NearestSpeed[Lane] = Cars[Ahead].Speed * .036f;
        }
    }
    UE_LOG(LogTemp, Display, TEXT("CarDriveMap traffic state live=%d visible_inner=%d visible_outer=%d inner_m=%.1f outer_m=%.1f inner_kph=%.1f outer_kph=%.1f sedan=%d van=%d truck=%d"),
        bSceneVisible, VisibleTraffic[0], VisibleTraffic[1], NearestDistance[0], NearestDistance[1], NearestSpeed[0], NearestSpeed[1],
        Kinds[0], Kinds[1], Kinds[2]);
}

void UCarDriveMap::LogRoadValidation() const
{
    if (!GetRoute())
    {
        return;
    }
    const FVector Axis = Route.Samples[0].Tangent.GetSafeNormal2D();
    bool bMonotonic = true;
    bool bShouldersMonotonic = true;
    int32 LegacyFoldRows = 0;
    for (int32 Index = 1; Index < Route.Samples.Num(); ++Index)
    {
        const auto& A = Route.Samples[Index - 1];
        const auto& B = Route.Samples[Index];
        bMonotonic &= ((B.Center - A.Center) | Axis) > 0.0;
        for (double Side : {-1.0, 1.0})
        {
            const FVector AEdge = SurfacePosition(A, Side * A.HalfWidth);
            const FVector BEdge = SurfacePosition(B, Side * B.HalfWidth);
            bShouldersMonotonic &= ((BEdge - AEdge) | Axis) > 0.0;
            LegacyFoldRows += ((BEdge + RightOf(B.Tangent) * (Side * 28000) - AEdge -
                RightOf(A.Tangent) * (Side * 28000)) | Axis) <= 0.0;
        }
    }
    bool bLanes = true;
    int32 LaneSamples = 0;
    for (double Distance = FCarDriveRoute::StagingCm + 50.0; Distance < Route.Length() - 50.0; Distance += 400)
    {
        const auto Sample = Route.Sample(Distance);
        for (double Lane : {-1.5, -.5, .5, 1.5})
        {
            const auto Probe = Route.Project(SurfacePosition(Sample, Lane * FCarDriveRoute::LaneWidthCm));
            bLanes &= FMath::Abs(Probe.Distance - Distance) < 65.0 &&
                FMath::Abs(Probe.SignedOffset - Lane * FCarDriveRoute::LaneWidthCm) < 10.0 && Probe.Offset < Probe.HalfWidth;
            ++LaneSamples;
        }
    }
    UE_LOG(LogTemp, Display, TEXT("CarDriveMap road validation map=%d length_m=%.1f four_lanes=%d monotonic=%d overview=%d"),
        static_cast<int32>(Selected), (Route.Length() - FCarDriveRoute::StagingCm) / 100.0, bLanes, bMonotonic, Route.Overview.Num());
    UE_LOG(LogTemp, Display, TEXT("CarDriveMap clearance map=%d lanes_checked=%d clear=%d terrain_monotonic=%d old_terrain_fold_rows=%d signs=%d tunnels=%d lamps=%d removed=%d"),
        static_cast<int32>(Selected), LaneSamples, bLanes && bShouldersMonotonic && FCarDriveRoute::TunnelWallCm > ShoulderEdge,
        bShouldersMonotonic, LegacyFoldRows, FacedSigns, Route.Tunnels.Num(), TunnelFixtures,
        RejectedObstructions + HiddenBackdrop.Num() + HiddenBackdropInstances.Num());
}

void UCarDriveMap::LogFleetValidation() const
{
    if (TrafficMeshes.Num() != TrafficKindCount)
    {
        return;
    }
    double LowestClearance = TNumericLimits<double>::Max();
    double HighestClearance = TNumericLimits<double>::Lowest();
    double MinimumGap = TNumericLimits<double>::Max();
    bool bModelsFit = true;
    bool bHitAll = true;
    bool bEscapeAll = true;
    for (int32 Kind = 0; Kind < TrafficKindCount; ++Kind)
    {
        const auto& Style = TrafficStyles[Kind];
        const auto Bounds = TrafficMeshes[Kind]->GetStaticMesh()->GetBounds();
        bModelsFit &= Bounds.BoxExtent.X < Style.HalfWidth && Bounds.BoxExtent.Y < Style.HalfLength &&
            FMath::Abs(Bounds.Origin.Z - Bounds.BoxExtent.Z) < 0.05;
        for (double Distance = 10500.0; Distance <= Route.Length() - 1000.0; Distance += 3750.0)
        {
            for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
            {
                const FTransform Pose = TrafficPose(Distance, Lane, Kind);
                for (double Axle : {Style.FrontAxle, Style.RearAxle, Style.SecondRearAxle})
                {
                    for (double Side : {-Style.HalfTrack, Style.HalfTrack})
                    {
                        const FVector Contact = Pose.TransformPosition(FVector(Axle, Side, 0.0));
                        const double Clearance = Contact.Z - Route.Project(Contact).Height;
                        LowestClearance = FMath::Min(LowestClearance, Clearance);
                        HighestClearance = FMath::Max(HighestClearance, Clearance);
                    }
                }
            }
        }
        const auto& Cars = TrafficLanes[1];
        const auto* Car = Cars.FindByPredicate([Kind](const FTrafficCar& Value) { return Value.Kind == Kind && Value.Distance > 11500; });
        if (Car)
        {
            const FTransform T = TrafficPose(Car->Distance, 1, Kind);
            const FVector Forward = T.GetUnitAxis(EAxis::X).GetSafeNormal2D();
            const FQuat Rot = FRotationMatrix::MakeFromX(Forward).ToQuat();
            const auto PlayerAt = [&](double Gap)
            {
                return FTransform(Rot, T.GetLocation() + Forward * (Style.HalfLength + 247.0 + Gap - 117.0));
            };
            const auto Outside = PlayerAt(48.0);
            const auto Inside = PlayerAt(-22.0);
            bHitAll &= WouldHitTraffic(Outside, Inside, Route.Project(Inside.GetLocation()));
            bEscapeAll &= !WouldHitTraffic(Inside, Outside, Route.Project(Outside.GetLocation()));
        }
        else
        {
            bHitAll = bEscapeAll = false;
        }
    }
    for (const auto& Cars : TrafficLanes)
    {
        for (int32 Index = 1; Index < Cars.Num(); ++Index)
        {
            MinimumGap = FMath::Min(MinimumGap, Cars[Index].Distance - Cars[Index - 1].Distance -
                TrafficStyles[Cars[Index].Kind].HalfLength - TrafficStyles[Cars[Index - 1].Kind].HalfLength);
        }
    }
    UE_LOG(LogTemp, Display, TEXT("CarDriveMap fleet validation types=%d model_bounds=%d ground=%d collision=%d retreat=%d min_clear_cm=%.2f max_clear_cm=%.2f min_bumper_gap_m=%.2f"),
        TrafficMeshes.Num(), bModelsFit, LowestClearance >= 1.55 && HighestClearance < 13.0,
        bHitAll, bEscapeAll, LowestClearance, HighestClearance, MinimumGap / 100.0);
}

TOptional<FTransform> UCarDriveMap::InspectTraffic(int32 Kind)
{
    if (Kind < 0 || Kind >= TrafficKindCount || !IsTickable())
    {
        return {};
    }
    const double PlayerDistance = Route.Project(TrafficPlayer->GetActorLocation()).Distance;
    double Nearest = TrafficViewRange;
    TOptional<FTransform> Result;
    for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(TrafficLanes); ++Lane)
    {
        for (const auto& Car : TrafficLanes[Lane])
        {
            const double Distance = FMath::Abs(Car.Distance - PlayerDistance);
            if (Car.Kind == Kind && Car.Slot != INDEX_NONE && Car.Distance > 2400.0 && Distance < Nearest)
            {
                Nearest = Distance;
                Result = TrafficPose(Car.Distance, Lane, Kind);
            }
        }
    }
    bInspectTraffic = Result.IsSet();
    return Result;
}
#endif

#undef LOCTEXT_NAMESPACE
