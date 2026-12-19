#pragma once

class AActor;
class UStaticMesh;
class UMaterialInterface;
struct FCarDriveRoute;
enum class ECarDriveMap : uint8;

namespace CarRoadFeatures
{
struct FBuiltFeatures
{
    int32 Signs = 0;
    int32 Lamps = 0;
};

FBuiltFeatures Build(AActor& Scene, UStaticMesh* Cube, UMaterialInterface* BasicMaterial,
    UMaterialInterface* Asphalt, UMaterialInterface* RoadLine, UMaterialInterface* Terrain, const FCarDriveRoute& Route, ECarDriveMap Map);
}
