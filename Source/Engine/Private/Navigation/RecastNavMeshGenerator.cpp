#include "Navigation/RecastNavMeshGenerator.h"

#include "Core/Literals/AngleFunctions.h"
#include "Core/Math/FMatrix.h"
#include "Core/Math/FVector4.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/APawn.h"
#include "Engine/Component/UPrimitiveComponent.h"
#include "Engine/Component/UStaticMeshComponent.h"
#include "Asset/FAssetManager.h"
#include "Asset/FMeshData.h"
#include "Asset/UStaticMesh.h"
#include "Engine/Navigation/ARecastNavMesh.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"
#include "Navigation/RecastHelpers.h"
#include "PhysicsRuntime/FKAggregateGeom.h"
#include "PhysicsRuntime/FPhysicsRuntime.h"
#include "PhysicsRuntime/FPhysXRelease.h"
#include "PhysicsRuntime/PhysicsConversion.h"
#include "PhysicsRuntime/UBodySetup.h"

#include <recastnavigation/DetourAlloc.h>
#include <recastnavigation/DetourNavMeshBuilder.h>
#include <recastnavigation/Recast.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <utility>

namespace Engine {

    struct FRecastNavMeshGenerator::FRecastGeometry {
        FBox mBounds{};
        Core::TArray<float> mVertices{};
        Core::TArray<int> mIndices{};
        Core::TArray<FVector4> mBoundaryPlanes{};
        bool mWalkable{true};
    };

    struct FRecastNavMeshGenerator::FRecastHeightField {
        FBox mBounds{};
        FMatrix mLocalToWorld{};
        FMatrix mWorldToLocal{};
        const PhysicsRuntime::FHeightFieldData* mData{};
    };

    struct FRecastNavMeshGenerator::FRecastBuildSettings {
        rcConfig mConfig{};
        float mAgentHeight{};
        float mAgentRadius{};
        float mTileWorldSize{};
    };

    class FRecastNavMeshGenerator::FRecastTileGenerator {
    public:
        static bool Build(const FRecastBuildSettings& Settings, const Core::TArray<FBox>& Bounds, const Core::TArray<FRecastGeometry>& Geometry, const Core::TArray<FRecastHeightField>& HeightFields, int TileX, int TileY, dtNavMesh& NavMesh, Core::FString& Error);

    private:
        static bool OverlapsTile(const FBox& Bounds, const rcConfig& Config);
        static bool ContainsPoint(const FBox& Box, const FVector& Point);
        static bool IsInsideSolid(const FVector& Point, const FRecastGeometry& Shape);

        static void FilterWalkableSpans(rcCompactHeightfield& Field, const Core::TArray<FBox>& Bounds, const Core::TArray<const FRecastGeometry*>& Geometry);

        static bool RasterizeGeometry(rcContext& Context, const rcConfig& Config, const Core::TArray<float>& Vertices, const Core::TArray<int>& Indices, Core::TArray<unsigned char>& Areas, rcHeightfield& Solid);
        static bool RasterizeHeightField(rcContext& Context, const rcConfig& Config, const FRecastHeightField& HeightField, Core::TArray<unsigned char>& Areas, rcHeightfield& Solid);
    };

    bool FRecastNavMeshGenerator::Build(const Engine::UWorld& World, const Engine::ARecastNavMesh& NavData, const Core::TArray<FBox>& Bounds, Engine::FDetourNavMeshPtr& OutMesh, Core::FString& Error) {
        FRecastBuildSettings Settings{};

        if (!ConfigureBuild(NavData, Settings, Error)) {
            return false;
        }

        Core::TArray<FBox> RecastBounds{};
        RecastBounds.reserve(Bounds.size());
        float MinHeight{std::numeric_limits<float>::infinity()};
        float MaxHeight{-std::numeric_limits<float>::infinity()};

		// Box 를 Recast 좌표계로 변환하고, 최소/최대 높이를 계산합니다.
        for (const auto& Box : Bounds) {
            if (!Box.mMinimum.IsFinite() || !Box.mMaximum.IsFinite() || Box.mMinimum.x >= Box.mMaximum.x || Box.mMinimum.y >= Box.mMaximum.y || Box.mMinimum.z >= Box.mMaximum.z) {
                Error = "Invalid NavMesh bounds.";

                return false;
            }

            const FVector A{Engine::ToRecastPosition(Box.mMinimum)};
            const FVector B{Engine::ToRecastPosition(Box.mMaximum)};
            RecastBounds.emplace_back(A.Min(B), A.Max(B));
            MinHeight = std::min(MinHeight, RecastBounds.back().mMinimum.y);
            MaxHeight = std::max(MaxHeight, RecastBounds.back().mMaximum.y);
        }

        std::set<std::pair<int, int>> Tiles{};

        // Recast 좌표계에서 타일 후보를 수집합니다. 
        // 여러개의 바운드가 하나의 타일 영역을 포함하는 경우 한번만 빌드되도록 합니다. 
        if (!CollectTiles(RecastBounds, Settings.mTileWorldSize, Tiles)) {
            Error = "NavMesh bounds exceed the Detour tile coordinate or tile count limits.";

            return false;
        }

		// Collect Tiles 가 XY 의 타일 정보를 수집했으므로, 높이 정보를 기반으로 NavMesh 의 높이 범위를 설정합니다.
        auto& Config{Settings.mConfig};
        Config.bmin[1] = std::floor(MinHeight / Config.ch) * Config.ch - Config.ch;
        Config.bmax[1] = std::ceil(MaxHeight / Config.ch) * Config.ch + static_cast<float>(Config.walkableHeight + 1) * Config.ch;
        const float VerticalCells{(Config.bmax[1] - Config.bmin[1]) / Config.ch};

        if (!std::isfinite(VerticalCells) || VerticalCells <= 0.0f || VerticalCells >= RC_SPAN_MAX_HEIGHT) {
            Error = "The combined NavMesh bounds exceed the Recast heightfield range. Increase Cell Height or reduce the bounds height.";

            return false;
        }

        
        Core::TArray<FRecastGeometry> Geometry{};
        Core::TArray<FRecastHeightField> HeightFields{};

		// Recast 좌표계에서 충돌 지오메트리를 수집합니다.
        if (!CollectRecastGeometry(World, Geometry, HeightFields, Error)) {
            return false;
        }

        Engine::FDetourNavMeshPtr Mesh{dtAllocNavMesh(), dtFreeNavMesh};
        constexpr int TileAndPolyBits{22};
        const int TileBits{static_cast<int>(std::bit_width(static_cast<unsigned int>(Tiles.size() - 1)))};

        dtNavMeshParams Params{};
        Params.orig[1] = Config.bmin[1];
        Params.tileWidth = Settings.mTileWorldSize;
        Params.tileHeight = Settings.mTileWorldSize;
        Params.maxTiles = 1 << TileBits; // 최대 타일 개수. 
        Params.maxPolys = 1 << (TileAndPolyBits - TileBits); // 타일 안의 폴리곤 개수. 
        // Detour NavMesh 는 22비트를 나눠서 타일 인덱스와 폴리곤 인덱스를 사용함. 
        // 따라서 타일/인덱스 에 몇비트를 각각 할당하느냐에 따라 타일/폴리곤 최대 개수가 정해짐. 
        // 현재 우리는 타일 개수를 우선하여 타일 개수에 맞게 비트를 할당하고, 남은 비트에 폴리곤 개수를 할당하도록 설정함. 

        if (Mesh == nullptr || dtStatusFailed(Mesh->init(&Params))) {
            Error = "Could not initialize the Detour navigation mesh.";

            return false;
        }

        bool HasWalkableTiles{};

        for (const auto& [X, Y] : Tiles) {
			// Recast 좌표계에서 타일을 생성합니다.
			// 이 안에서 Recast 좌표계에서 충돌 지오메트리를 기반으로 타일을 생성하고, Detour NavMesh 에 추가합니다.
            if (!FRecastTileGenerator::Build(Settings, RecastBounds, Geometry, HeightFields, X, Y, *Mesh, Error)) {
                Error = "NavMesh tile (" + std::to_string(X) + ", " + std::to_string(Y) + "): " + Error;

                return false;
            }

            HasWalkableTiles |= Mesh->getTileAt(X, Y, 0) != nullptr;
        }

        OutMesh = HasWalkableTiles ? std::move(Mesh) : Engine::FDetourNavMeshPtr{nullptr, dtFreeNavMesh};

        return true;
    }

    bool FRecastNavMeshGenerator::ConfigureBuild(const Engine::ARecastNavMesh& NavData, FRecastBuildSettings& Settings, Core::FString& Error) {
        constexpr int MaxPaddedTileSide{1024};
        constexpr int MaxWalkableRadius{127};

        auto& Config{Settings.mConfig};
        Config.cs = NavData.GetCellSize().GetBase();
        Config.ch = NavData.GetCellHeight().GetBase();
        Config.tileSize = NavData.GetTileSizeInCells();
        Config.walkableSlopeAngle = Core::Math::ToDegrees(NavData.GetMaxSlopeAngle());
        Settings.mAgentHeight = NavData.GetAgentHeight().GetBase();
        Settings.mAgentRadius = NavData.GetAgentRadius().GetBase();
        Settings.mTileWorldSize = Config.cs * static_cast<float>(Config.tileSize);
        const float MaxStepHeight{NavData.GetMaxStepHeight().GetBase()};

        if (!std::isfinite(Settings.mTileWorldSize) || !std::isfinite(Config.ch) || !std::isfinite(Settings.mAgentHeight) || !std::isfinite(Settings.mAgentRadius) || !std::isfinite(MaxStepHeight) || !std::isfinite(Config.walkableSlopeAngle) || Config.cs <= 0.0f || Config.ch <= 0.0f || Config.tileSize <= 0 || Settings.mTileWorldSize <= 0.0f || Settings.mAgentHeight <= 0.0f || Settings.mAgentRadius < 0.0f || MaxStepHeight < 0.0f || Config.walkableSlopeAngle < 0.0f || Config.walkableSlopeAngle >= 90.0f) {
            Error = "Invalid NavMesh agent or tile settings.";

            return false;
        }

        const float HeightCells{std::ceil(Settings.mAgentHeight / Config.ch)};
        const float ClimbCells{std::floor(MaxStepHeight / Config.ch)};
        const float RadiusCells{std::ceil(Settings.mAgentRadius / Config.cs)};

        if (HeightCells < 3.0f || HeightCells >= RC_SPAN_MAX_HEIGHT || ClimbCells >= RC_SPAN_MAX_HEIGHT || RadiusCells > MaxWalkableRadius) {
            Error = "NavMesh agent dimensions are outside the Recast voxel limits for this cell size.";

            return false;
        }

        Config.walkableHeight = static_cast<int>(HeightCells);
        Config.walkableClimb = static_cast<int>(ClimbCells);
        Config.walkableRadius = static_cast<int>(RadiusCells);
        Config.borderSize = Config.walkableRadius + 3;

        if (Config.tileSize > MaxPaddedTileSide - 2 * Config.borderSize) {
            Error = "The padded NavMesh tile exceeds 1024 cells per side.";

            return false;
        }

        Config.width = Config.tileSize + 2 * Config.borderSize;
        Config.height = Config.width;
        Config.maxEdgeLen = Config.tileSize;
        Config.maxSimplificationError = 1.3f;
        Config.mergeRegionArea = 20 * 20;
        Config.maxVertsPerPoly = DT_VERTS_PER_POLYGON;
        Config.detailSampleDist = 6.0f * Config.cs;
        Config.detailSampleMaxError = Config.ch;

        return true;
    }

    bool FRecastNavMeshGenerator::CollectTiles(const Core::TArray<FBox>& Bounds, float TileWorldSize, std::set<std::pair<int, int>>& Tiles) {
        constexpr int MaxTiles{1 << 14};
        constexpr double MinCoordinate{static_cast<double>(std::numeric_limits<int>::min())};
        constexpr double MaxCoordinate{static_cast<double>(std::numeric_limits<int>::max())};

        for (const auto& Box : Bounds) {
            const double FirstX{std::floor(static_cast<double>(Box.mMinimum.x) / TileWorldSize)};
            const double FirstY{std::floor(static_cast<double>(Box.mMinimum.z) / TileWorldSize)};
            const double EndX{std::ceil(static_cast<double>(Box.mMaximum.x) / TileWorldSize)};
            const double EndY{std::ceil(static_cast<double>(Box.mMaximum.z) / TileWorldSize)};

            if (FirstX < MinCoordinate || FirstY < MinCoordinate || EndX > MaxCoordinate || EndY > MaxCoordinate || (EndX - FirstX) * (EndY - FirstY) > MaxTiles) {
                return false;
            }

            for (int X{static_cast<int>(FirstX)}; X < static_cast<int>(EndX); ++X) {
                for (int Y{static_cast<int>(FirstY)}; Y < static_cast<int>(EndY); ++Y) {
                    Tiles.emplace(X, Y);

                    if (Tiles.size() > MaxTiles) {
                        return false;
                    }
                }
            }
        }

        return true;
    }

    bool FRecastNavMeshGenerator::CollectRecastGeometry(const Engine::UWorld& World, Core::TArray<FRecastGeometry>& Geometry, Core::TArray<FRecastHeightField>& HeightFields, Core::FString& Error) {
        const auto* Physics{World.GetPhysicsRuntime()};

        for (const Engine::ULevel* Level : World.GetActiveLevels()) {
            if (Level == nullptr) {
                continue;
            }

            for (const auto& Actor : Level->GetActors()) {
                if (Actor == nullptr || Actor->IsPendingDestroy() || Actor->IsA<Engine::APawn>()) {
                    continue;
                }

                for (const auto& Component : Actor->GetComponents()) {
                    const auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(Component.get())};

                    // primitive 가 아니면 패스
                    if (Primitive == nullptr || !Primitive->IsRegistered()
                        || !Primitive->AffectsNavigation() || Primitive->IsSimulatingPhysics()) {
                        continue;
                    }

                    const auto* StaticMesh{CoreUObject::Cast<Engine::UStaticMeshComponent>(Primitive)};
                    // WesternDesertTown의 표시용 지형 타일도 NavMesh 표면으로 사용합니다.
                    // 이 타일의 물리 충돌은 Landscape 높이필드가 담당합니다.
                    const bool IsWesternTerrain{StaticMesh != nullptr
                        && StaticMesh->GetMeshPath().starts_with("Meshes/WesternDesertTown/StaticTerrain/")};
                    const auto& Body{Primitive->GetBodyInstance()};

                    if (!IsWesternTerrain && (!Body.IsQueryCollisionEnabled()
                            || Body.GetCollisionResponse() != PhysicsRuntime::ECollisionResponse::Block)) {
                        continue;
                    }

                    const auto& Transform{Primitive->GetTransform()};

                    if (StaticMesh != nullptr && (IsWesternTerrain || StaticMesh->UsesMeshGeometryForNavigation())) {
                        const Asset::FMeshData* MeshPtr{&StaticMesh->GetMeshData()};
                        if (MeshPtr->GetIndices().empty() && !StaticMesh->GetMeshPath().empty()) {
                            if (auto* Assets{World.GetAssets()}; Assets != nullptr) {
                                Core::FString LoadError{};
                                if (const auto* Loaded{Assets->LoadMesh(StaticMesh->GetMeshPath(), LoadError)}; Loaded != nullptr) {
                                    MeshPtr = &Loaded->GetMeshData();
                                }
                            }
                        }
                        const auto& Mesh{*MeshPtr};
                        FRecastGeometry Surface{};
                        Surface.mWalkable = IsWesternTerrain || Primitive->IsNavigationWalkable();
                        bool First{true};
                        for (const auto& Position : Mesh.GetPositions()) {
                            const FVector Point{Engine::ToRecastPosition(Transform.TransformPosition(Position))};
                            if (!Point.IsFinite()) {
                                Error = "Invalid navigation mesh geometry on " + Actor->GetName() + ".";
                                return false;
                            }
                            if (First) {
                                Surface.mBounds = {Point, Point};
                                First = false;
                            } else {
                                Surface.mBounds.mMinimum = Surface.mBounds.mMinimum.Min(Point);
                                Surface.mBounds.mMaximum = Surface.mBounds.mMaximum.Max(Point);
                            }
                            Surface.mVertices.insert(Surface.mVertices.end(), {Point.x, Point.y, Point.z});
                        }
                        const auto& Indices{Mesh.GetIndices()};
                        // Engine -> Recast 좌표 변환은 handedness를 반전합니다.
                        const bool Mirrored{Transform.mScale.x * Transform.mScale.y * Transform.mScale.z < 0.0f};
                        for (size_t Index{}; Index + 2 < Indices.size(); Index += 3) {
                            Surface.mIndices.insert(Surface.mIndices.end(), {
                                static_cast<int>(Indices[Index]),
                                static_cast<int>(Indices[Index + (Mirrored ? 1 : 2)]),
                                static_cast<int>(Indices[Index + (Mirrored ? 2 : 1)])});
                        }
                        if (!Surface.mIndices.empty()) {
                            Geometry.push_back(std::move(Surface));
                        }
                        continue;
                    }

                    const auto* Setup{Primitive->GetBodySetup()};
                    if (Setup == nullptr) {
                        continue;
                    }

                    const auto& Shapes{Setup->GetAggGeom()};

                    // 지형 전체를 감싸는 Box 하나와 지형 충돌 참조를 저장합니다. 
                    // 이걸 나중에 타일 빌드 시에 사용하여 Navmesh 를 빌드합니다. 
                    if (const auto* HeightField{Setup->GetHeightField()}; HeightField != nullptr && !AppendHeightField(*HeightField, Transform.ToMatrix(), HeightFields)) {
                        Error = "Invalid heightfield collision on " + Actor->GetName() + ".";

                        return false;
                    }

                    const size_t FirstShape{Geometry.size()};
                    for (const auto& Element : Shapes.mBoxElems) {
                        AppendBox(Element, Transform, Geometry);
                    }

                    for (const auto& Element : Shapes.mSphereElems) {
                        const auto Sphere{Element.GetScaled(Transform.mScale)};
                        AppendRoundShape(Sphere.mRadius.GetBase(), 0.0f, Sphere.mCenter, FQuat{}, Transform, Geometry);
                    }

                    for (const auto& Element : Shapes.mSphylElems) {
                        const auto Capsule{Element.GetScaled(Transform.mScale)};
                        AppendRoundShape(Capsule.mRadius.GetBase(), Capsule.mLength.GetBase() * 0.5f, Capsule.mCenter, Capsule.mRotation.Quaternion(), Transform, Geometry);
                    }

                    if (Physics == nullptr && !Shapes.mConvexElems.empty()) {
                        Error = "PhysX is required to read the convex collision on " + Actor->GetName() + ".";

                        return false;
                    }

                    for (const auto& Element : Shapes.mConvexElems) {
                        AppendConvex(Element, Transform, *Physics, Geometry);
                    }

                    for (size_t Index{FirstShape}; Index < Geometry.size(); ++Index) {
                        Geometry[Index].mWalkable = Primitive->IsNavigationWalkable();
                    }
                }
            }
        }

        return true;
    }

    void FRecastNavMeshGenerator::AppendGeometry(std::span<const FVector> Positions, std::span<const int> Indices, const FVector& Interior, Core::TArray<FRecastGeometry>& Geometry) {
        FRecastGeometry Shape{};
        Shape.mVertices.reserve(Positions.size() * 3);
        Shape.mIndices.reserve(Indices.size());
        Shape.mBoundaryPlanes.reserve(Indices.size() / 3);
        const FVector First{Engine::ToRecastPosition(Positions.front())};
        Shape.mBounds = FBox{First, First};

        for (const FVector& Position : Positions) {
            const FVector RecastPosition{Engine::ToRecastPosition(Position)};

            if (!RecastPosition.IsFinite()) {
                return;
            }

            Shape.mVertices.insert(Shape.mVertices.end(), {RecastPosition.x, RecastPosition.y, RecastPosition.z});
            Shape.mBounds.mMinimum = Shape.mBounds.mMinimum.Min(RecastPosition);
            Shape.mBounds.mMaximum = Shape.mBounds.mMaximum.Max(RecastPosition);
        }

        for (size_t Index{}; Index < Indices.size(); Index += 3) {
            const int FirstIndex{Indices[Index]};
            const int SecondIndex{Indices[Index + 1]};
            const int ThirdIndex{Indices[Index + 2]};
            const FVector& A{Positions[FirstIndex]};
            const FVector& B{Positions[SecondIndex]};
            const FVector& C{Positions[ThirdIndex]};
            FVector Normal{(B - A).Cross(C - A)};

            if (!Normal.Normalize()) {
                continue;
            }

            const bool IsOutward{Normal.Dot(A - Interior) > 0.0f};
            Shape.mIndices.insert(Shape.mIndices.end(), {FirstIndex, IsOutward ? ThirdIndex : SecondIndex, IsOutward ? SecondIndex : ThirdIndex});
            const FVector PlaneNormal{Engine::ToRecastPosition(IsOutward ? Normal : -Normal)};
            Shape.mBoundaryPlanes.emplace_back(PlaneNormal, -PlaneNormal.Dot(Engine::ToRecastPosition(A)));
        }

        if (!Shape.mIndices.empty()) {
            Geometry.push_back(std::move(Shape));
        }
    }

    void FRecastNavMeshGenerator::AppendBox(const PhysicsRuntime::FKBoxElem& Element, const FTransform& Transform, Core::TArray<FRecastGeometry>& Geometry) {
        const PhysicsRuntime::FKBoxElem Box{Element.GetScaled(Transform.mScale)};

        if (!physx::PxBoxGeometry{PhysicsRuntime::ToPxVec3(Box.mHalfExtent)}.isValid()) {
            return;
        }

        Core::TStaticArray<FVector, 8> Positions{};
        const FQuat Rotation{Box.mRotation.Quaternion()};

        for (size_t Index{}; Index < Positions.size(); ++Index) {
            const FVector Extent{(Index & 1) != 0 ? Box.mHalfExtent.x : -Box.mHalfExtent.x, (Index & 2) != 0 ? Box.mHalfExtent.y : -Box.mHalfExtent.y, (Index & 4) != 0 ? Box.mHalfExtent.z : -Box.mHalfExtent.z};
            Positions[Index] = Transform.TransformPositionNoScale(Box.mCenter + Rotation.RotateVector(Extent));
        }

        constexpr int Indices[]{0, 1, 3, 0, 3, 2, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 3, 7, 1, 7, 5};
        AppendGeometry(Positions, Indices, Transform.TransformPositionNoScale(Box.mCenter), Geometry);
    }

    void FRecastNavMeshGenerator::AppendRoundShape(float Radius, float HalfLength, const FVector& Center, const FQuat& Rotation, const FTransform& Transform, Core::TArray<FRecastGeometry>& Geometry) {
        if (!std::isfinite(Radius) || !std::isfinite(HalfLength) || Radius <= 0.0f || HalfLength < 0.0f) {
            return;
        }

        constexpr int SliceCount{16};
        constexpr int HemisphereSteps{6};
        constexpr float HalfPi{std::numbers::pi_v<float> * 0.5f};
        constexpr float ElevationStep{HalfPi / HemisphereSteps};
        constexpr float AzimuthStep{std::numbers::pi_v<float> * 2.0f / SliceCount};
        Core::TArray<FVector> Positions{};
        Core::TArray<int> Indices{};

        const auto ToWorld{[&](const FVector& Point) {
            return Transform.TransformPositionNoScale(Center + Rotation.RotateVector(Point));
        }};

        const auto AddRing{[&](float Elevation, float HeightOffset) {
            const float RingRadius{Radius * std::cos(Elevation)};
            const float Height{HeightOffset + Radius * std::sin(Elevation)};

            for (int Slice{}; Slice < SliceCount; ++Slice) {
                const float Azimuth{AzimuthStep * static_cast<float>(Slice)};
                Positions.push_back(ToWorld({RingRadius * std::cos(Azimuth), RingRadius * std::sin(Azimuth), Height}));
            }
        }};

        Positions.push_back(ToWorld({0.0f, 0.0f, -HalfLength - Radius}));

        for (int Ring{1}; Ring <= HemisphereSteps; ++Ring) {
            AddRing(-HalfPi + ElevationStep * static_cast<float>(Ring), -HalfLength);
        }

        for (int Ring{HalfLength > 0.0f ? 0 : 1}; Ring < HemisphereSteps; ++Ring) {
            AddRing(ElevationStep * static_cast<float>(Ring), HalfLength);
        }

        const int LastRing{static_cast<int>(Positions.size()) - SliceCount};
        const int TopPole{static_cast<int>(Positions.size())};
        Positions.push_back(ToWorld({0.0f, 0.0f, HalfLength + Radius}));

        for (int Slice{}; Slice < SliceCount; ++Slice) {
            const int NextSlice{(Slice + 1) % SliceCount};
            Indices.insert(Indices.end(), {0, 1 + Slice, 1 + NextSlice, TopPole, LastRing + Slice, LastRing + NextSlice});

            for (int Ring{1}; Ring < LastRing; Ring += SliceCount) {
                const int A{Ring + Slice};
                const int B{Ring + NextSlice};
                Indices.insert(Indices.end(), {A, B, B + SliceCount, A, B + SliceCount, A + SliceCount});
            }
        }

        AppendGeometry(Positions, Indices, Transform.TransformPositionNoScale(Center), Geometry);
    }

    void FRecastNavMeshGenerator::AppendConvex(const PhysicsRuntime::FKConvexElem& Element, const FTransform& Transform, const PhysicsRuntime::FPhysicsRuntime& Runtime, Core::TArray<FRecastGeometry>& Geometry) {
        const std::unique_ptr<physx::PxConvexMesh, PhysicsRuntime::FPhysXRelease> Mesh{Runtime.CreateConvexMesh(Element)};
        const physx::PxConvexMeshGeometry Convex{Mesh.get(), physx::PxMeshScale{PhysicsRuntime::ToPxVec3(Transform.mScale)}};

        if (Mesh == nullptr || !Convex.isValid()) {
            return;
        }

        Core::TArray<FVector> Positions{};
        Core::TArray<int> Indices{};
        FVector Interior{};
        Positions.reserve(Mesh->getNbVertices());

        for (physx::PxU32 Index{}; Index < Mesh->getNbVertices(); ++Index) {
            const FVector Position{Transform.TransformPosition(PhysicsRuntime::ToFVector(Mesh->getVertices()[Index]))};
            Positions.push_back(Position);
            Interior += Position;
        }

        for (physx::PxU32 Index{}; Index < Mesh->getNbPolygons(); ++Index) {
            physx::PxHullPolygon Polygon{};

            if (Mesh->getPolygonData(Index, Polygon)) {
                const auto* Face{Mesh->getIndexBuffer() + Polygon.mIndexBase};

                for (int Vertex{2}; Vertex < Polygon.mNbVerts; ++Vertex) {
                    Indices.insert(Indices.end(), {Face[0], Face[Vertex - 1], Face[Vertex]});
                }
            }
        }

        AppendGeometry(Positions, Indices, Interior / static_cast<float>(Positions.size()), Geometry);
    }

    bool FRecastNavMeshGenerator::AppendHeightField(const PhysicsRuntime::FHeightFieldData& Data, const FMatrix& LocalToWorld, Core::TArray<FRecastHeightField>& HeightFields) {
        const Uint64 Side{Data.mSamplesPerSide};
        if (Side < 2 || Side * Side > static_cast<Uint64>(std::numeric_limits<int>::max()) / 6 || Data.mSamples.size() != Side * Side || !std::isfinite(Data.mQuadSize) || Data.mQuadSize <= 0.0f || !std::isfinite(Data.mMinimumHeight) || !std::isfinite(Data.mMaximumHeight) || Data.mMinimumHeight > Data.mMaximumHeight) {
            return false;
        }

        const Uint64 Quads{Side - 1};
        if (!Data.mQuadHoleMasks.empty() && Data.mQuadHoleMasks.size() != Quads * Quads) {
            return false;
        }

        FMatrix WorldToLocal{};
        if (!LocalToWorld.TryInverse(WorldToLocal)) {
            return false;
        }

        const float Extent{static_cast<float>(Side - 1) * Data.mQuadSize};
        const FBox LocalBounds{{0.0f, 0.0f, Data.mMinimumHeight}, {Extent, Extent, Data.mMaximumHeight}};
        const FBox WorldBounds{LocalBounds.Transformed(LocalToWorld)};
        const FVector A{Engine::ToRecastPosition(WorldBounds.mMinimum)};
        const FVector B{Engine::ToRecastPosition(WorldBounds.mMaximum)};
        if (!A.IsFinite() || !B.IsFinite()) {
            return false;
        }

        HeightFields.push_back({FBox{A.Min(B), A.Max(B)}, LocalToWorld, WorldToLocal, &Data});
        return true;
    }

    bool FRecastNavMeshGenerator::FRecastTileGenerator::Build(const FRecastBuildSettings& Settings, const Core::TArray<FBox>& Bounds, const Core::TArray<FRecastGeometry>& Geometry, const Core::TArray<FRecastHeightField>& HeightFields, int TileX, int TileY, dtNavMesh& NavMesh, Core::FString& Error) {
        // 타일 경계 너머의 지형과 장애물도 보행 판정에 반영하도록 수평 범위에 패딩을 붙입니다.
        rcConfig Config{Settings.mConfig};
        const float Padding{static_cast<float>(Config.borderSize) * Config.cs};
        Config.bmin[0] = static_cast<float>(TileX) * Settings.mTileWorldSize - Padding;
        Config.bmin[2] = static_cast<float>(TileY) * Settings.mTileWorldSize - Padding;
        Config.bmax[0] = static_cast<float>(static_cast<double>(TileX) + 1.0) * Settings.mTileWorldSize + Padding;
        Config.bmax[2] = static_cast<float>(static_cast<double>(TileY) + 1.0) * Settings.mTileWorldSize + Padding;

        // 패딩을 포함한 타일 범위와 겹치는 충돌 도형과 Landscape 높이필드만 고릅니다.
        Core::TArray<const FRecastGeometry*> Input{};

        for (const auto& Shape : Geometry) {
            if (OverlapsTile(Shape.mBounds, Config)) {
                Input.push_back(&Shape);
            }
        }

        Core::TArray<const FRecastHeightField*> HeightFieldInput{};
        for (const auto& HeightField : HeightFields) {
            if (OverlapsTile(HeightField.mBounds, Config)) {
                HeightFieldInput.push_back(&HeightField);
            }
        }

        // 충돌 입력이 없는 영역은 빈 타일로 처리하고 다음 타일로 넘어갑니다.
        if (Input.empty() && HeightFieldInput.empty()) {
            return true;
        }

        // 보행 표면이 허용 범위 안에 있는지 검사할 때 쓸 NavMesh Bounds Volume을 모읍니다.
        Core::TArray<FBox> TileBounds{};

        for (const auto& Box : Bounds) {
            if (OverlapsTile(Box, Config)) {
                TileBounds.push_back(Box);
            }
        }

        // Solid는 수평 격자 칸마다 충돌 삼각형이 차지하는 수직 구간(span)을 저장합니다.
        rcContext Context{false};
        const std::unique_ptr<rcHeightfield, decltype(&rcFreeHeightField)> Solid{rcAllocHeightfield(), rcFreeHeightField};

        if (Solid == nullptr || !rcCreateHeightfield(&Context, *Solid, Config.width, Config.height, Config.bmin, Config.bmax, Config.cs, Config.ch)) {
            Error = "Could not allocate the Recast heightfield.";

            return false;
        }

        // 일반 충돌 도형과 타일 주변의 Landscape 삼각형을 같은 Solid에 기록합니다.
        Core::TArray<unsigned char> Areas{};

        for (const auto* Shape : Input) {
            // 장애물의 윗면은 rasterization에는 포함하되 보행 면으로 표시하지 않습니다.
            // Low-hanging 필터가 낮은 장애물을 승격할 수 있으므로 compact 단계에서도 검사합니다.
            Areas.assign(Shape->mIndices.size() / 3, RC_NULL_AREA);
            if (!Shape->mWalkable) {
                if (!rcRasterizeTriangles(&Context, Shape->mVertices.data(),
                        static_cast<int>(Shape->mVertices.size() / 3), Shape->mIndices.data(),
                        Areas.data(), static_cast<int>(Areas.size()), *Solid, Config.walkableClimb)) {
                    Error = "Could not rasterize navigation obstacle.";
                    return false;
                }
                continue;
            }
            if (!RasterizeGeometry(Context, Config, Shape->mVertices, Shape->mIndices, Areas, *Solid)) {
                Error = "Could not rasterize collision geometry.";

                return false;
            }
        }

        for (const auto* HeightField : HeightFieldInput) {
            if (!RasterizeHeightField(Context, Config, *HeightField, Areas, *Solid)) {
                Error = "Could not rasterize heightfield collision.";

                return false;
            }
        }

        // 허용 단차 안의 낮은 장애물 표면은 보행 후보로 표시합니다.
        // 큰 낙차가 있거나 머리 위 공간이 부족한 표면은 보행 후보에서 제외합니다.
        rcFilterLowHangingWalkableObstacles(&Context, Config.walkableClimb, *Solid);
        rcFilterLedgeSpans(&Context, Config.walkableHeight, Config.walkableClimb, *Solid);
        rcFilterWalkableLowHeightSpans(&Context, Config.walkableHeight, *Solid);

        // 남은 보행 표면과 인접 셀 사이의 연결을 Compact에 저장합니다.
        const std::unique_ptr<rcCompactHeightfield, decltype(&rcFreeCompactHeightfield)> Compact{rcAllocCompactHeightfield(), rcFreeCompactHeightfield};

        // 
        if (Compact == nullptr || !rcBuildCompactHeightfield(&Context, Config.walkableHeight, Config.walkableClimb, *Solid, *Compact)) {
            Error = "Could not compact the Recast heightfield.";

            return false;
        }

        if (Compact->spanCount == 0) {
            return true;
        }

        // Bounds Volume 밖에 있거나 바로 위가 충돌 도형 내부인 표면을 제외합니다.
        FilterWalkableSpans(*Compact, TileBounds, Input);

        // 벽과 장애물 경계에서 에이전트 반지름만큼 거리를 둔 뒤, 남은 표면을 보행 영역으로 묶습니다.
        if (!rcErodeWalkableArea(&Context, Config.walkableRadius, *Compact) || !rcBuildRegionsMonotone(&Context, *Compact, Config.borderSize, Config.minRegionArea, Config.mergeRegionArea)) {
            Error = "Could not erode or partition the walkable areas.";

            return false;
        }

        // 보행 영역의 윤곽선을 추출하고 결과 범위에서 타일 패딩을 걷어냅니다.
        const std::unique_ptr<rcContourSet, decltype(&rcFreeContourSet)> Contours{rcAllocContourSet(), rcFreeContourSet};

        if (Contours == nullptr || !rcBuildContours(&Context, *Compact, Config.maxSimplificationError, Config.maxEdgeLen, *Contours)) {
            Error = "Could not build tile contours.";

            return false;
        }

        if (Contours->nconts == 0) {
            return true;
        }

        // 윤곽선 안을 경로 탐색에 사용할 폴리곤으로 나눕니다.
        const std::unique_ptr<rcPolyMesh, decltype(&rcFreePolyMesh)> Polygons{rcAllocPolyMesh(), rcFreePolyMesh};

        if (Polygons == nullptr || !rcBuildPolyMesh(&Context, *Contours, Config.maxVertsPerPoly, *Polygons)) {
            Error = "Could not build tile polygons.";

            return false;
        }

        if (Polygons->npolys == 0) {
            return true;
        }

        if (Polygons->npolys > NavMesh.getParams()->maxPolys) {
            Error = "The tile has too many polygons for the Detour mesh.";

            return false;
        }

        // 폴리곤 내부의 지형 높이를 더 세밀하게 표현하는 삼각형을 만듭니다.
        const std::unique_ptr<rcPolyMeshDetail, decltype(&rcFreePolyMeshDetail)> Detail{rcAllocPolyMeshDetail(), rcFreePolyMeshDetail};

        if (Detail == nullptr || !rcBuildPolyMeshDetail(&Context, *Polygons, *Compact, Config.detailSampleDist, Config.detailSampleMaxError, *Detail)) {
            Error = "Could not build the tile detail mesh.";

            return false;
        }

        for (int Index{}; Index < Polygons->npolys; ++Index) {
            Polygons->areas[Index] = 0;
            Polygons->flags[Index] = 1;
        }

        // 폴리곤과 디테일 메시를 Detour 타일 바이너리로 변환할 입력을 구성합니다.
        dtNavMeshCreateParams Params{};
        Params.verts = Polygons->verts;
        Params.vertCount = Polygons->nverts;
        Params.polys = Polygons->polys;
        Params.polyAreas = Polygons->areas;
        Params.polyFlags = Polygons->flags;
        Params.polyCount = Polygons->npolys;
        Params.nvp = Polygons->nvp;
        Params.detailMeshes = Detail->meshes;
        Params.detailVerts = Detail->verts;
        Params.detailVertsCount = Detail->nverts;
        Params.detailTris = Detail->tris;
        Params.detailTriCount = Detail->ntris;
        Params.tileX = TileX;
        Params.tileY = TileY;
        Params.walkableHeight = Settings.mAgentHeight;
        Params.walkableRadius = Settings.mAgentRadius;
        Params.walkableClimb = static_cast<float>(Config.walkableClimb) * Config.ch;
        Params.cs = Config.cs;
        Params.ch = Config.ch;
        Params.buildBvTree = true;
        std::copy_n(Polygons->bmin, 3, Params.bmin);
        std::copy_n(Polygons->bmax, 3, Params.bmax);

        unsigned char* Data{};
        int DataSize{};

        if (!dtCreateNavMeshData(&Params, &Data, &DataSize)) {
            Error = "Could not create Detour tile data.";

            return false;
        }

        std::unique_ptr<unsigned char, decltype(&dtFree)> TileData{Data, dtFree};

        if (dtStatusFailed(NavMesh.addTile(TileData.get(), DataSize, DT_TILE_FREE_DATA, 0, nullptr))) {
            Error = "Could not insert the tile into the Detour navigation mesh.";

            return false;
        }

        // 등록에 성공하면 DT_TILE_FREE_DATA에 따라 Detour가 타일 버퍼를 해제합니다.
        TileData.release();

        return true;
    }

    bool FRecastNavMeshGenerator::FRecastTileGenerator::OverlapsTile(const FBox& Bounds, const rcConfig& Config) {
        return Bounds.mMinimum.x <= Config.bmax[0] && Bounds.mMaximum.x >= Config.bmin[0] && Bounds.mMinimum.y <= Config.bmax[1] && Bounds.mMaximum.y >= Config.bmin[1] && Bounds.mMinimum.z <= Config.bmax[2] && Bounds.mMaximum.z >= Config.bmin[2];
    }

    bool FRecastNavMeshGenerator::FRecastTileGenerator::ContainsPoint(const FBox& Box, const FVector& Point) {
        return Point.x >= Box.mMinimum.x && Point.x <= Box.mMaximum.x && Point.y >= Box.mMinimum.y && Point.y <= Box.mMaximum.y && Point.z >= Box.mMinimum.z && Point.z <= Box.mMaximum.z;
    }

    bool FRecastNavMeshGenerator::FRecastTileGenerator::IsInsideSolid(const FVector& Point, const FRecastGeometry& Shape) {
        return !Shape.mBoundaryPlanes.empty() && ContainsPoint(Shape.mBounds, Point)
            && std::ranges::all_of(Shape.mBoundaryPlanes, [&Point](const FVector4& Plane) {
            return Plane.x * Point.x + Plane.y * Point.y + Plane.z * Point.z + Plane.w < 0.0f;
        });
    }

    void FRecastNavMeshGenerator::FRecastTileGenerator::FilterWalkableSpans(rcCompactHeightfield& Field, const Core::TArray<FBox>& Bounds, const Core::TArray<const FRecastGeometry*>& Geometry) {
        for (int Z{}; Z < Field.height; ++Z) {
            const float WorldZ{Field.bmin[2] + (static_cast<float>(Z) + 0.5f) * Field.cs};

            for (int X{}; X < Field.width; ++X) {
                const float WorldX{Field.bmin[0] + (static_cast<float>(X) + 0.5f) * Field.cs};
                const rcCompactCell& Cell{Field.cells[X + Z * Field.width]};

                for (unsigned int Index{Cell.index}; Index < Cell.index + Cell.count; ++Index) {
                    const float WorldY{Field.bmin[1] + static_cast<float>(Field.spans[Index].y) * Field.ch};
                    const FVector Surface{WorldX, WorldY, WorldZ};
                    const FVector Probe{WorldX, WorldY + 0.01f * Field.ch, WorldZ};
                    const bool InsideBounds{std::ranges::any_of(Bounds, [&Surface](const FBox& Box) {
                        return ContainsPoint(Box, Surface);
                    })};

                    const FVector BelowSurface{WorldX, WorldY - 1.01f * Field.ch, WorldZ};
                    if (!InsideBounds || std::ranges::any_of(Geometry, [&Probe, &BelowSurface](const FRecastGeometry* Shape) {
                        return IsInsideSolid(Probe, *Shape)
                            || (!Shape->mWalkable && IsInsideSolid(BelowSurface, *Shape));
                    })) {
                        Field.areas[Index] = RC_NULL_AREA;
                    }
                }
            }
        }
    }

    bool FRecastNavMeshGenerator::FRecastTileGenerator::RasterizeGeometry(rcContext& Context, const rcConfig& Config, const Core::TArray<float>& Vertices, const Core::TArray<int>& Indices, Core::TArray<unsigned char>& Areas, rcHeightfield& Solid) {
        const int VertexCount{static_cast<int>(Vertices.size() / 3)};
        const int TriangleCount{static_cast<int>(Indices.size() / 3)};
        Areas.assign(TriangleCount, RC_NULL_AREA);
        rcMarkWalkableTriangles(&Context, Config.walkableSlopeAngle, Vertices.data(), VertexCount, Indices.data(), TriangleCount, Areas.data());

        return rcRasterizeTriangles(&Context, Vertices.data(), VertexCount, Indices.data(), Areas.data(), TriangleCount, Solid, Config.walkableClimb);
    }

    bool FRecastNavMeshGenerator::FRecastTileGenerator::RasterizeHeightField(rcContext& Context, const rcConfig& Config, const FRecastHeightField& HeightField, Core::TArray<unsigned char>& Areas, rcHeightfield& Solid) {
        const auto& Data{*HeightField.mData};
        const FVector A{Engine::FromRecastPosition(Config.bmin)};
        const FVector B{Engine::FromRecastPosition(Config.bmax)};
        const FBox WorldBounds{A.Min(B), A.Max(B)};
        const FBox LocalBounds{WorldBounds.Transformed(HeightField.mWorldToLocal)};
        if (!LocalBounds.mMinimum.IsFinite() || !LocalBounds.mMaximum.IsFinite()) {
            return false;
        }

        const double LastQuad{static_cast<double>(Data.mSamplesPerSide - 1)};
        const auto StartQuad{[&Data, LastQuad](float Position) {
            return static_cast<int>(std::clamp(std::floor(static_cast<double>(Position) / Data.mQuadSize) - 1.0, 0.0, LastQuad));
        }};
        const auto EndQuad{[&Data, LastQuad](float Position) {
            return static_cast<int>(std::clamp(std::ceil(static_cast<double>(Position) / Data.mQuadSize) + 1.0, 0.0, LastQuad));
        }};
        const int MinX{StartQuad(LocalBounds.mMinimum.x)};
        const int MinY{StartQuad(LocalBounds.mMinimum.y)};
        const int MaxX{EndQuad(LocalBounds.mMaximum.x)};
        const int MaxY{EndQuad(LocalBounds.mMaximum.y)};
        if (MinX >= MaxX || MinY >= MaxY) {
            return true;
        }

        const int Stride{MaxX - MinX + 1};
        Core::TArray<float> Vertices{};
        Core::TArray<int> Indices{};
        Vertices.reserve(static_cast<size_t>(Stride) * (MaxY - MinY + 1) * 3);
        Indices.reserve(static_cast<size_t>(MaxX - MinX) * (MaxY - MinY) * 6);

        constexpr float MaxHeightSample{static_cast<float>(std::numeric_limits<std::uint16_t>::max())};
        for (int Y{MinY}; Y <= MaxY; ++Y) {
            const size_t Row{static_cast<size_t>(Y) * Data.mSamplesPerSide};
            for (int X{MinX}; X <= MaxX; ++X) {
                const float Weight{static_cast<float>(Data.mSamples[Row + X]) / MaxHeightSample};
                const float Height{std::lerp(Data.mMinimumHeight, Data.mMaximumHeight, Weight)};
                const FVector Position{Engine::ToRecastPosition(HeightField.mLocalToWorld.TransformPosition({Data.mQuadSize * X, Data.mQuadSize * Y, Height}))};
                if (!Position.IsFinite()) {
                    return false;
                }

                Vertices.insert(Vertices.end(), {Position.x, Position.y, Position.z});
            }
        }

        const Index_t Quads{Data.mSamplesPerSide - 1};
        for (int Y{}; Y < MaxY - MinY; ++Y) {
            const Index_t QuadRow{static_cast<Index_t>(MinY + Y) * Quads};
            for (int X{}; X < MaxX - MinX; ++X) {
                const int Corner{Y * Stride + X};
                const int Right{Corner + 1};
                const int NextRow{Corner + Stride};
                const int Opposite{NextRow + 1};
                const Uint8 HoleMask{Data.mQuadHoleMasks.empty() ? Uint8{} : Data.mQuadHoleMasks[QuadRow + static_cast<Index_t>(MinX + X)]};

                if ((HoleMask & PhysicsRuntime::HeightFieldTriangle0Hole) == 0) {
                    Indices.insert(Indices.end(), {Corner, NextRow, Data.mSetTessFlag ? Opposite : Right});
                }
                if ((HoleMask & PhysicsRuntime::HeightFieldTriangle1Hole) == 0) {
                    if (Data.mSetTessFlag) {
                        Indices.insert(Indices.end(), {Corner, Opposite, Right});
                    } else {
                        Indices.insert(Indices.end(), {Right, NextRow, Opposite});
                    }
                }
            }
        }

        return Indices.empty() || RasterizeGeometry(Context, Config, Vertices, Indices, Areas, Solid);
    }

}
