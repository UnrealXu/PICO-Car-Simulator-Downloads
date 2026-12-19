#include "CarRoadFeatures.h"

#include "CarDriveMap.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
enum ERoadSign : int32
{
    Limit70, Limit60, Limit50, Limit40, Curve, Grade, TunnelAhead, Lights, TunnelExit, Finish500, Finish100, Finish,
    Start, Emergency, TunnelPortal, Crossing
};

FVector Right(const FVector& Tangent)
{
    return FVector::CrossProduct(FVector::UpVector, Tangent).GetSafeNormal();
}

FVector At(const FCarRoadSample& Row, double Across, double Height)
{
    return Row.Center + Right(Row.Tangent) * Across + FVector::UpVector * Height;
}

struct FRoadQuads
{
    TArray<FVector> Points;
    TArray<FVector> Normals;
    TArray<FVector2D> UV;
    TArray<int32> Triangles;

    void Quad(FVector A, FVector B, FVector C, FVector D, FVector2D UvA, FVector2D UvB, FVector2D UvC, FVector2D UvD, bool bReverse = false)
    {
        const int32 Start = Points.Num();
        Points.Append({A, B, C, D});
        UV.Append({UvA, UvB, UvC, UvD});
        const FVector Normal = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
        for (int32 Index = 0; Index < 4; ++Index)
        {
            Normals.Add(bReverse ? -Normal : Normal);
        }
        if (bReverse)
        {
            Triangles.Append({Start, Start + 2, Start + 1, Start + 1, Start + 2, Start + 3});
        }
        else
        {
            Triangles.Append({Start, Start + 1, Start + 2, Start + 1, Start + 3, Start + 2});
        }
    }

    void Emit(UProceduralMeshComponent& Component, int32 Section, UMaterialInterface* Material) const
    {
        if (!Points.IsEmpty())
        {
            Component.CreateMeshSection_LinearColor(Section, Points, Triangles, Normals, UV, {}, {}, false);
            Component.SetMaterial(Section, Material);
        }
    }
};

UProceduralMeshComponent* NewMesh(AActor& Scene, const FVector& Origin, float CullDistance)
{
    auto* Mesh = NewObject<UProceduralMeshComponent>(&Scene);
    Mesh->SetupAttachment(Scene.GetRootComponent());
    Mesh->SetRelativeLocation(Origin);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->SetCastShadow(false);
    Mesh->SetCullDistance(CullDistance);
    Mesh->RegisterComponent();
    return Mesh;
}

void AddFixtures(AActor& Scene, UStaticMesh* Cube, UMaterialInterface* Material,
    const TArray<FTransform>& Transforms, int32 Distance = 25500)
{
    if (Transforms.IsEmpty())
    {
        return;
    }
    auto* Mesh = NewObject<UHierarchicalInstancedStaticMeshComponent>(&Scene);
    Mesh->SetupAttachment(Scene.GetRootComponent());
    Mesh->SetStaticMesh(Cube);
    Mesh->SetMaterial(0, Material);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->SetCastShadow(false);
    Mesh->SetCullDistances(Distance * 9 / 10, Distance);
    Mesh->AddInstances(Transforms, false, false, false);
    Mesh->RegisterComponent();
}

struct FBoard
{
    ERoadSign Type;
    double Distance;
    double Width;
    double Height;
    double MountHeight;
    int32 Direction;
    bool bOverhead = false;
};

int32 BuildSigns(AActor& Scene, UStaticMesh* Cube, UMaterialInterface* Metal, const FCarDriveRoute& Route, ECarDriveMap Map)
{
    auto* Artwork = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/Roads/M_RoadSigns.M_RoadSigns"));
    if (!Artwork)
    {
        UE_LOG(LogTemp, Error, TEXT("CarDriveMap road sign material unavailable"));
        return 0;
    }
    TArray<FBoard> Signs;
    const double StartAt = FCarDriveRoute::StagingCm;
    const double EndAt = Route.Length();
    const ERoadSign Limit = Route.PostedSpeedKph == 70 ? Limit70 : (Route.PostedSpeedKph == 60 ? Limit60 : Limit50);
    Signs.Add({Start, StartAt + 2700, 258, 175, 260, 1});
    Signs.Add({Finish500, EndAt - 50000, 262, 166, 270, 1});
    Signs.Add({Finish100, EndAt - 10000, 251, 166, 264, 1});
    Signs.Add({Limit40, EndAt - 8600, 130, 130, 225, 1});
    Signs.Add({Finish, EndAt - 1050, 322, 214, 305, 1});
    Signs.Add({Finish, EndAt + FCarDriveRoute::ParkingApronCm + 2400.0, 388, 238, 325, 1});
    for (double FromStart : {9200.0, 79000.0, 175000.0, 264000.0, 354000.0, 443000.0})
    {
        const double Distance = StartAt + FromStart;
        if (!Route.IsTunnelAt(Distance, 16000, 3500))
        {
            Signs.Add({Limit, Distance, 133, 133, 224, 1});
            Signs.Add({Limit, Distance + 1600, 133, 133, 224, -1});
        }
    }
    for (double FromStart : {15500.0, 73500.0, 182000.0, 292000.0, 387000.0, 451000.0})
    {
        const double Distance = StartAt + FromStart;
        if (Map == ECarDriveMap::Mountain && !Route.IsTunnelAt(Distance, 7500, 5000))
        {
            const auto Ahead = Route.Sample(Distance + 5000.0);
            Signs.Add({FMath::Abs(Ahead.Tangent.Z) >= .037 ? Grade : Curve, Distance, 172, 172, 257, 1});
        }
    }
    for (double Zebra : Route.Crossings)
    {
        for (int32 Direction : {1, -1})
        {
            Signs.Add({Crossing, Zebra - Direction * 5900.0, 172, 172, 253, Direction});
            Signs.Add({Limit40, Zebra - Direction * 4600.0, 131, 131, 223, Direction});
        }
    }
    for (const auto& Tunnel : Route.Tunnels)
    {
        for (int32 Direction : {1, -1})
        {
            const double Entry = Direction > 0 ? Tunnel.Entrance : Tunnel.Exit;
            const double Exit = Direction > 0 ? Tunnel.Exit : Tunnel.Entrance;
            Signs.Add({TunnelAhead, Entry - Direction * 10000, 265, 174, 270, Direction});
            Signs.Add({Limit50, Entry - Direction * 5700, 133, 133, 225, Direction});
            Signs.Add({Lights, Entry - Direction * 2350, 278, 181, 264, Direction});
            Signs.Add({TunnelPortal, Entry - Direction * 690, 373, 177, 704, Direction, true});
            Signs.Add({Emergency, Entry + Direction * 6700, 138, 103, 213, Direction});
            Signs.Add({Emergency, Entry + Direction * 18300, 138, 103, 213, Direction});
            Signs.Add({TunnelExit, Exit - Direction * 3650, 196, 130, 216, Direction});
            if (Limit != Limit50)
            {
                Signs.Add({Limit, Exit + Direction * 4900, 133, 133, 225, Direction});
            }
        }
    }

    Signs.Sort([](const FBoard& A, const FBoard& B) { return A.Distance < B.Distance; });
    TArray<FTransform> Supports;
    for (int32 First = 0; First < Signs.Num();)
    {
        const double BlockEnd = Signs[First].Distance + 40000;
        const FVector Origin = Route.Sample(Signs[First].Distance).Center;
        FRoadQuads Quad, Back;
        for (; First < Signs.Num() && Signs[First].Distance <= BlockEnd; ++First)
        {
            const FBoard& Board = Signs[First];
            auto Row = Route.Sample(Board.Distance);
            Row.Center += Row.Tangent.GetSafeNormal2D() * FMath::Max(0.0, Board.Distance - EndAt);
            const FVector Heading = Row.Tangent.GetSafeNormal2D() * Board.Direction;
            const FVector ScreenRight = Right(Heading);
            const bool bInside = Route.IsTunnelAt(Board.Distance);
            const double Offset = bInside ? FCarDriveRoute::TunnelWallCm - 34.0 : Row.HalfWidth + Board.Width * .5 + 78.0;
            const FVector Center = At(Row, Board.Direction * (Board.bOverhead ? 350.0 : Offset), Board.MountHeight);
            const FQuat Mount = FRotationMatrix::MakeFromXZ(Heading, FVector::UpVector).ToQuat();
            const FVector HalfW = ScreenRight * (Board.Width * .5);
            const FVector HalfH = FVector::UpVector * (Board.Height * .5);
            const FVector P = Center - Origin - Heading * 3.0;
            const FVector BackCenter = Center - Origin + Heading * 3.0;
            const FVector2D Min((Board.Type % 4 + .008) * .25, (Board.Type / 4 + .008) * .25);
            const FVector2D Max = Min + FVector2D(.246);
            Quad.Quad(P - HalfW + HalfH, P + HalfW + HalfH, P - HalfW - HalfH, P + HalfW - HalfH,
                Min, FVector2D(Max.X, Min.Y), FVector2D(Min.X, Max.Y), Max, true);
            // Only one face is visible from each direction, avoiding depth fighting at road-sign distances.
            Back.Quad(BackCenter - HalfW + HalfH, BackCenter + HalfW + HalfH,
                BackCenter - HalfW - HalfH, BackCenter + HalfW - HalfH, {}, {}, {}, {});
            if (Board.bOverhead)
            {
                Supports.Emplace(Mount, At(Row, 0, Board.MountHeight + Board.Height * .5), FVector(.18, 23.0, .16));
                for (double Side : {-1.0,1.0})
                {
                    Supports.Emplace(Mount, At(Row, Side * 1130.0, Board.MountHeight * .5), FVector(.20, .20, Board.MountHeight / 100.0 + 1));
                }
            }
            else if (!bInside)
            {
                Supports.Emplace(Mount, Center + Heading * 11.0 - FVector::UpVector * (Board.MountHeight * .53),
                    FVector(.10, .10, Board.MountHeight / 100.0));
            }
        }
        auto* Mesh = NewMesh(Scene, Origin, 30000);
        Quad.Emit(*Mesh, 0, Artwork);
        Back.Emit(*Mesh, 1, Metal);
    }
    AddFixtures(Scene, Cube, Metal, Supports);
    return Signs.Num();
}

void BuildTerminal(AActor& Scene, const FCarDriveRoute& Route, UMaterialInterface* Asphalt, UMaterialInterface* RoadLine)
{
    const auto& End = Route.Samples.Last();
    const FVector Along = End.Tangent.GetSafeNormal2D();
    const FVector Across = Right(End.Tangent);
    const auto Point = [&](double X, double Y, double Z = 0.0) { return Along * X + Across * Y + FVector::UpVector * Z; };
    auto* Mesh = NewMesh(Scene, End.Center, 46000);
    FRoadQuads Surface, Markings;
    const double Edge = End.HalfWidth - 135.0;
    const double EndX = FCarDriveRoute::ParkingApronCm;
    const auto UV = [&](FVector Local) { return FVector2D((End.Center.X + Local.X) / 250, (End.Center.Y + Local.Y) / 250); };
    const FVector A = Point(0, -Edge), B = Point(0, Edge), C = Point(EndX, -Edge), D = Point(EndX, Edge);
    Surface.Quad(A, B, C, D, UV(A), UV(B), UV(C), UV(D));
    const auto Line = [&](double A0, double A1, double B0, double B1)
    {
        Markings.Quad(Point(A0, B0, 1.0), Point(A0, B1, 1.0), Point(A1, B0, 1.0), Point(A1, B1, 1.0), {}, {}, {}, {});
    };
    // Keep the middle of the apron clear for slowing, turning and reversing.
    Line(230.0, 4050.0, 805.0, 818.0);
    Line(230.0, 4050.0, -818.0, -805.0);
    for (double X = 820.0; X <= 3730.0; X += 340.0)
    {
        Line(X, X + 11.0, 819.0, Edge - 44.0);
        Line(X, X + 11.0, -Edge + 44.0, -819.0);
    }
    Line(4240.0, 4258.0, -Edge + 25.0, Edge - 25.0);
    Surface.Emit(*Mesh, 0, Asphalt);
    Markings.Emit(*Mesh, 1, RoadLine);
}

int32 BuildTunnels(AActor& Scene, UStaticMesh* Cube, UMaterialInterface* Metal, UMaterialInterface* Terrain, const FCarDriveRoute& Route)
{
    if (Route.Tunnels.IsEmpty())
    {
        return 0;
    }
    auto* Concrete = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/Roads/M_TunnelConcrete.M_TunnelConcrete"));
    auto* Road = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/Roads/M_TunnelRoad.M_TunnelRoad"));
    auto* Lamp = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/CarConfigurator/VRWeather/Roads/M_TunnelLamp.M_TunnelLamp"));
    if (!Concrete || !Road || !Lamp)
    {
        UE_LOG(LogTemp, Error, TEXT("CarDriveMap tunnel material unavailable"));
        return 0;
    }
    const FVector2D Profile[] = {{-1020,0},{-1020,475},{-960,584},{-807,656},{-570,704},{0,729},
        {570,704},{807,656},{960,584},{1020,475},{1020,0}};
    TArray<FTransform> Fixtures, Diffusers, LaneLines;
    for (const auto& Tunnel : Route.Tunnels)
    {
        constexpr double SectionLength = 6500.0;
        for (double Begin = Tunnel.Entrance; Begin < Tunnel.Exit; Begin += SectionLength)
        {
            const double End = FMath::Min(Begin + SectionLength, Tunnel.Exit);
            const FVector Origin = Route.Sample(Begin).Center;
            auto* Mesh = NewMesh(Scene, Origin, 38000);
            FRoadQuads Inside, Outside, Floor, Divider, Earth;
            // Start at the outer rim and rise into the hill, leaving the entire portal open.
            const auto Hillside = [&](const FCarRoadSample& Row, FVector2D Rim)
            {
                const double Depth = FMath::Min(Row.Distance - Tunnel.Entrance, Tunnel.Exit - Row.Distance);
                const double Blend = FMath::SmoothStep(80.0, 4800.0, Depth);
                const double Flank = Rim.X / 1020.0;
                const double LandWidth = 3150.0 + 550.0 * FMath::Sin(Row.Distance / 4800.0);
                const double Across = Rim.X * 1.065 + Blend * Flank * LandWidth;
                const double Crown = (1.0 - Flank * Flank) * (930.0 + 180.0 * FMath::Sin(Row.Distance / 1800.0));
                return At(Row, Across, Rim.Y * 1.09 + Blend * (Crown - 85.0 * Flank * Flank)) - Origin;
            };
            auto A = Route.Sample(Begin);
            for (double Next = Begin + 360; A.Distance < End; Next += 360)
            {
                const auto B = Route.Sample(FMath::Min(Next, End));
                const FVector2D UVa(A.Distance / 100.0, FMath::Min(A.Distance - Tunnel.Entrance, Tunnel.Exit - A.Distance) / 100.0);
                const FVector2D UVb(B.Distance / 100.0, FMath::Min(B.Distance - Tunnel.Entrance, Tunnel.Exit - B.Distance) / 100.0);
                for (int32 Index = 0; Index + 1 < UE_ARRAY_COUNT(Profile); ++Index)
                {
                    const auto L = Profile[Index];
                    const auto R = Profile[Index + 1];
                    Inside.Quad(At(A, L.X, L.Y) - Origin, At(A, R.X, R.Y) - Origin,
                        At(B, L.X, L.Y) - Origin, At(B, R.X, R.Y) - Origin, UVa, UVa, UVb, UVb, true);
                    const FVector EA = Hillside(A, L), EB = Hillside(A, R);
                    const FVector EC = Hillside(B, L), ED = Hillside(B, R);
                    const auto UV = [](const FVector& V) { return FVector2D(V.X, V.Y) / 300.; };
                    if (A.Distance > Tunnel.Entrance + 80.0 && B.Distance < Tunnel.Exit - 80.0)
                    {
                        Earth.Quad(EA, EB, EC, ED, UV(EA), UV(EB), UV(EC), UV(ED));
                    }
                    Outside.Quad(At(A, L.X * 1.065, L.Y * 1.09) - Origin, At(A, R.X * 1.065, R.Y * 1.09) - Origin,
                        At(B, L.X * 1.065, L.Y * 1.09) - Origin, At(B, R.X * 1.065, R.Y * 1.09) - Origin, UVa, UVa, UVb, UVb);
                }
                Floor.Quad(At(A, -1020, .85) - Origin, At(A, 1020, .85) - Origin,
                    At(B, -1020, .85) - Origin, At(B, 1020, .85) - Origin, UVa, UVa, UVb, UVb);
                for (double Side : {-1.0, 1.0})
                {
                    const double Line = Side * FCarDriveRoute::LaneWidthCm;
                    Divider.Quad(At(A, Line - 6, 1.6) - Origin, At(A, Line + 6, 1.6) - Origin,
                        At(B, Line - 6, 1.6) - Origin, At(B, Line + 6, 1.6) - Origin, {}, {}, {}, {});
                }
                A = B;
                if (Next >= End)
                {
                    break;
                }
            }
            Inside.Emit(*Mesh, 0, Concrete);
            Outside.Emit(*Mesh, 1, Metal);
            Floor.Emit(*Mesh, 2, Road);
            Divider.Emit(*Mesh, 3, Lamp);
            Earth.Emit(*Mesh, 4, Terrain);
        }
        for (double Distance = FMath::CeilToDouble((Tunnel.Entrance + 700.0) / 1600.0) * 1600;
            Distance < Tunnel.Exit - 420.0; Distance += 1600)
        {
            const auto Row = Route.Sample(Distance);
            const FQuat Facing = Row.Tangent.Rotation().Quaternion();
            for (double Side : {-1.0, 1.0})
            {
                Fixtures.Emplace(Facing, At(Row, Side * 456.0, 672.0), FVector(1.58, .48, .12));
                Diffusers.Emplace(Facing, At(Row, Side * 456.0, 663.0), FVector(1.40, .40, .10));
            }
        }
        for (double Distance : {Tunnel.Entrance, Tunnel.Exit})
        {
            const auto Row = Route.Sample(Distance);
            const FVector Origin = Row.Center;
            auto* Mesh = NewMesh(Scene, Origin, 32000);
            FRoadQuads Frame;
            for (int32 Index = 0; Index + 1 < UE_ARRAY_COUNT(Profile); ++Index)
            {
                const auto L = Profile[Index];
                const auto R = Profile[Index + 1];
                Frame.Quad(At(Row, L.X, L.Y) - Origin, At(Row, R.X, R.Y) - Origin,
                    At(Row, L.X * 1.065, L.Y * 1.09) - Origin, At(Row, R.X * 1.065, R.Y * 1.09) - Origin,
                    {}, {}, {}, {}, Distance == Tunnel.Exit);
            }
            Frame.Emit(*Mesh, 0, Metal);
        }
        for (int32 Direction : {1, -1})
        {
            const double Entry = Direction > 0 ? Tunnel.Entrance : Tunnel.Exit;
            for (double Offset : {6700.0, 18300.0})
            {
                const auto Row = Route.Sample(Entry + Direction * (Offset + 310.0));
                const FQuat Facing = Row.Tangent.Rotation().Quaternion();
                Fixtures.Emplace(Facing, At(Row, Direction * 1008.0, 131.0), FVector(1.68, .14, 2.62));
                Diffusers.Emplace(Facing, At(Row, Direction * 991.0, 269.0), FVector(1.54, .09, .085));
            }
        }
    }
    AddFixtures(Scene, Cube, Metal, Fixtures, 24000);
    AddFixtures(Scene, Cube, Lamp, Diffusers, 23500);
    return Diffusers.Num();
}
}

CarRoadFeatures::FBuiltFeatures CarRoadFeatures::Build(AActor& Scene, UStaticMesh* Cube, UMaterialInterface* BasicMaterial,
    UMaterialInterface* Asphalt, UMaterialInterface* RoadLine, UMaterialInterface* Terrain, const FCarDriveRoute& Route, ECarDriveMap Map)
{
    auto* Metal = UMaterialInstanceDynamic::Create(BasicMaterial, &Scene);
    Metal->SetVectorParameterValue(TEXT("Color"), FLinearColor(.20f, .234f, .264f));
    BuildTerminal(Scene, Route, Asphalt, RoadLine);
    return {BuildSigns(Scene, Cube, Metal, Route, Map), BuildTunnels(Scene, Cube, Metal, Terrain, Route)};
}
