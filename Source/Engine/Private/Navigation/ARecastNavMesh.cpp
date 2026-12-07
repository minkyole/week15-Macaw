#include "Engine/Navigation/ARecastNavMesh.h"

#include "Core/Literals/UnitLiterals.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Navigation/RecastHelpers.h"
#include "Navigation/RecastNavMeshDebugDraw.h"
#include "Navigation/RecastNavMeshGenerator.h"
#include "Serialization/MemoryArchive.h"

#include <recastnavigation/DetourCommon.h>
#include <recastnavigation/DetourNavMeshQuery.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>

using namespace Core::Literals;

namespace Engine {

    namespace {
        constexpr Uint32 BakedNavMeshVersion{1};
        constexpr Int32 MaxBakedTiles{1 << 14};
        constexpr Int32 MaxTileAndPolyBits{22};

        std::size_t AlignTileSize(std::size_t Size) {
            return (Size + 3) & ~std::size_t{3};
        }

        bool ValidateTile(std::span<const Uint8> Bytes, const dtNavMeshParams& Params) {
            dtMeshHeader Header{};
            if (Bytes.size() < sizeof(Header) || Bytes.size() > std::numeric_limits<Int32>::max()) {
                return false;
            }

            std::memcpy(&Header, Bytes.data(), sizeof(Header));
            if (Header.magic != DT_NAVMESH_MAGIC || Header.version != DT_NAVMESH_VERSION || Header.polyCount <= 0 || Header.polyCount > Params.maxPolys || Header.vertCount <= 0 || Header.maxLinkCount <= 0 || Header.detailMeshCount < 0 || Header.detailVertCount < 0 || Header.detailTriCount < 0 || Header.bvNodeCount < 0 || Header.offMeshConCount < 0 || Header.offMeshConCount > Header.polyCount || Header.offMeshBase != Header.polyCount - Header.offMeshConCount || Header.detailMeshCount != Header.offMeshBase) {
                return false;
            }

            if (Header.x == std::numeric_limits<Int32>::min() || Header.x == std::numeric_limits<Int32>::max() || Header.y == std::numeric_limits<Int32>::min() || Header.y == std::numeric_limits<Int32>::max() || Header.layer < 0 || !std::isfinite(Header.bvQuantFactor) || Header.bvQuantFactor <= 0.0f) {
                return false;
            }

            const std::size_t PolygonOffset{AlignTileSize(sizeof(Header)) + AlignTileSize(sizeof(float) * 3 * Header.vertCount)};
            const std::size_t DetailMeshOffset{PolygonOffset + AlignTileSize(sizeof(dtPoly) * Header.polyCount) + AlignTileSize(sizeof(dtLink) * Header.maxLinkCount)};
            const std::size_t DetailTriOffset{DetailMeshOffset + AlignTileSize(sizeof(dtPolyDetail) * Header.detailMeshCount) + AlignTileSize(sizeof(float) * 3 * Header.detailVertCount)};
            const std::size_t TreeOffset{DetailTriOffset + AlignTileSize(sizeof(Uint8) * 4 * Header.detailTriCount)};
            const std::size_t OffMeshOffset{TreeOffset + AlignTileSize(sizeof(dtBVNode) * Header.bvNodeCount)};
            if (OffMeshOffset + AlignTileSize(sizeof(dtOffMeshConnection) * Header.offMeshConCount) != Bytes.size()) {
                return false;
            }

            for (int Index{}; Index < Header.polyCount; ++Index) {
                dtPoly Polygon{};
                std::memcpy(&Polygon, Bytes.data() + PolygonOffset + sizeof(Polygon) * Index, sizeof(Polygon));
                const bool IsOffMesh{Index >= Header.offMeshBase};
                if (Polygon.vertCount < (IsOffMesh ? 2 : 3) || Polygon.vertCount > DT_VERTS_PER_POLYGON || Polygon.getType() != (IsOffMesh ? DT_POLYTYPE_OFFMESH_CONNECTION : DT_POLYTYPE_GROUND)) {
                    return false;
                }

                for (int Edge{}; Edge < Polygon.vertCount; ++Edge) {
                    const unsigned short Neighbor{Polygon.neis[Edge]};
                    if (Polygon.verts[Edge] >= Header.vertCount || ((Neighbor & DT_EXT_LINK) != 0 ? Neighbor > (DT_EXT_LINK | 7) : Neighbor > Header.polyCount)) {
                        return false;
                    }
                }

                if (!IsOffMesh) {
                    dtPolyDetail Detail{};
                    std::memcpy(&Detail, Bytes.data() + DetailMeshOffset + sizeof(Detail) * Index, sizeof(Detail));
                    if (static_cast<Uint64>(Detail.vertBase) + Detail.vertCount > static_cast<Uint64>(Header.detailVertCount) || static_cast<Uint64>(Detail.triBase) + Detail.triCount > static_cast<Uint64>(Header.detailTriCount)) {
                        return false;
                    }

                    for (Uint32 Triangle{}; Triangle < Detail.triCount; ++Triangle) {
                        const auto* Indices{Bytes.data() + DetailTriOffset + (static_cast<std::size_t>(Detail.triBase) + Triangle) * 4};
                        const int VertexCount{Polygon.vertCount + Detail.vertCount};
                        if (Indices[0] >= VertexCount || Indices[1] >= VertexCount || Indices[2] >= VertexCount) {
                            return false;
                        }
                    }
                }
            }

            for (int Index{}; Index < Header.bvNodeCount; ++Index) {
                dtBVNode Node{};
                std::memcpy(&Node, Bytes.data() + TreeOffset + sizeof(Node) * Index, sizeof(Node));
                if (Node.i >= Header.offMeshBase || static_cast<std::int64_t>(Node.i) < static_cast<std::int64_t>(Index) - Header.bvNodeCount) {
                    return false;
                }
            }

            for (int Index{}; Index < Header.offMeshConCount; ++Index) {
                dtOffMeshConnection Connection{};
                std::memcpy(&Connection, Bytes.data() + OffMeshOffset + sizeof(Connection) * Index, sizeof(Connection));
                if (Connection.poly < Header.offMeshBase || Connection.poly >= Header.polyCount || (Connection.side > 7 && Connection.side != 0xff)) {
                    return false;
                }
            }

            return true;
        }

        bool AddBakedTile(dtNavMesh& Mesh, std::span<const Uint8> Bytes, dtTileRef TileRef, Core::FString& Error) {
            std::unique_ptr<Uint8, decltype(&dtFree)> Tile{static_cast<Uint8*>(dtAlloc(Bytes.size(), DT_ALLOC_PERM)), dtFree};
            if (Tile == nullptr) {
                Error = "Cannot allocate the baked Detour tile";
                return false;
            }

            std::memcpy(Tile.get(), Bytes.data(), Bytes.size());
            if (dtStatusFailed(Mesh.addTile(Tile.get(), static_cast<int>(Bytes.size()), DT_TILE_FREE_DATA, TileRef, nullptr))) {
                Error = "Cannot add the baked Detour tile";
                return false;
            }

            Tile.release();
            return true;
        }
    }

    class FPImplRecastNavMesh {
    public:
        FPImplRecastNavMesh(Engine::ARecastNavMesh::FBakedNavMesh Mesh, float HorizontalExtent, float VerticalExtent);

    public:
        bool InitializeQuery();
        const Engine::ARecastNavMesh::FBakedNavMesh& GetMesh() const;
        Engine::FNavigationPath FindPath(const FVector& Start, const FVector& Goal) const;
        bool FindNearestPolygonCenter(const FVector& Location, FVector& OutCenter, const std::function<bool(const FVector&)>& IsUsable) const;
        bool TraceNavigation(const FVector& Start, const FVector& End, float VerticalExtent, float& Fraction, FVector& Normal) const;
        void Draw(Engine::FPrimitiveDrawInterface& DrawInterface) const;

    private:
        static bool IsQueryLimitExceeded(dtStatus Status);
        static bool IsWithinProjectionExtent(const float* Position, const float* Projected, const float* Extents);

    private:
        static constexpr int mMaxQueryNodes{4096};

        Engine::ARecastNavMesh::FBakedNavMesh mMesh{};
        std::unique_ptr<dtNavMeshQuery, decltype(&dtFreeNavMeshQuery)> mQuery{nullptr, dtFreeNavMeshQuery};
        float mHorizontalExtent{};
        float mVerticalExtent{};
    };

    FPImplRecastNavMesh::FPImplRecastNavMesh(Engine::ARecastNavMesh::FBakedNavMesh Mesh, float HorizontalExtent, float VerticalExtent)
		: mMesh{std::move(Mesh)},
		  mQuery{dtAllocNavMeshQuery(), dtFreeNavMeshQuery},
		  mHorizontalExtent{HorizontalExtent},
		  mVerticalExtent{VerticalExtent} {
    }

    bool FPImplRecastNavMesh::InitializeQuery() {
        return mQuery != nullptr && dtStatusSucceed(mQuery->init(mMesh.get(), mMaxQueryNodes));
    }

    const Engine::ARecastNavMesh::FBakedNavMesh& FPImplRecastNavMesh::GetMesh() const {
        return mMesh;
    }

    Engine::FNavigationPath FPImplRecastNavMesh::FindPath(const FVector& Start, const FVector& Goal) const {
        // NaN이나 무한대가 포함된 좌표는 Detour에 전달하기 전에 실패로 처리합니다.
        if (!Start.IsFinite() || !Goal.IsFinite()) {
            return {Engine::ENavigationPathStatus::Failed};
        }

        // 출발점과 목표점을 Y축이 위쪽인 Recast 좌표계로 변환합니다.
        const FVector RecastStart{Engine::ToRecastPosition(Start)};
        const FVector RecastGoal{Engine::ToRecastPosition(Goal)};
        const float StartPosition[]{RecastStart.x, RecastStart.y, RecastStart.z};
        const float GoalPosition[]{RecastGoal.x, RecastGoal.y, RecastGoal.z};
        // 각 입력점 주변에서 후보 폴리곤을 찾을 박스의 축별 반폭을 지정합니다.
        const float Extents[]{mHorizontalExtent, mVerticalExtent, mHorizontalExtent};
        const dtQueryFilter Filter{};
        dtPolyRef StartRef{};
        dtPolyRef GoalRef{};
        float ProjectedStart[3]{};
        float ProjectedGoal[3]{};

        // 출발점 근처의 폴리곤 참조와 그 폴리곤 위에 투영된 위치를 함께 얻습니다.
        if (dtStatusFailed(mQuery->findNearestPoly(StartPosition, Extents, &Filter, &StartRef, ProjectedStart))) {
            return {Engine::ENavigationPathStatus::Failed};
        }

        // Detour가 반환한 폴리곤 참조와 투영점까지의 축별 거리를 확인합니다.
        if (StartRef == 0 || !IsWithinProjectionExtent(StartPosition, ProjectedStart, Extents)) {
            return {Engine::ENavigationPathStatus::StartOutsideNavMesh};
        }

        // 목표점도 같은 방식으로 투영해 경로 탐색에 쓸 끝 폴리곤과 위치를 확보합니다.
        if (dtStatusFailed(mQuery->findNearestPoly(GoalPosition, Extents, &Filter, &GoalRef, ProjectedGoal))) {
            return {Engine::ENavigationPathStatus::Failed};
        }

        if (GoalRef == 0 || !IsWithinProjectionExtent(GoalPosition, ProjectedGoal, Extents)) {
            return {Engine::ENavigationPathStatus::GoalOutsideNavMesh};
        }

        // Corridor에는 출발 폴리곤부터 통과할 폴리곤의 참조가 순서대로 들어갑니다.
        Core::TArray<dtPolyRef> Corridor{};
        Corridor.resize(mMaxQueryNodes);
        int CorridorCount{};
        const dtStatus PathStatus{mQuery->findPath(StartRef, GoalRef, ProjectedStart, ProjectedGoal, &Filter, Corridor.data(), &CorridorCount, mMaxQueryNodes)};

        // 탐색 노드나 폴리곤 결과 버퍼가 부족하면 QueryLimitExceeded를 반환합니다.
        if (IsQueryLimitExceeded(PathStatus)) {
            return {Engine::ENavigationPathStatus::QueryLimitExceeded};
        }

        if (dtStatusFailed(PathStatus)) {
            return {Engine::ENavigationPathStatus::Failed};
        }

        // 탐색 결과에 폴리곤 경로가 비어 있으면 도달 불가로 처리합니다.
        if (CorridorCount == 0) {
            return {Engine::ENavigationPathStatus::Unreachable};
        }

        // Detour의 부분 결과 플래그가 있거나 마지막 폴리곤이 목표와 다르면 부분 경로입니다.
        const dtPolyRef LastPolygon{Corridor[CorridorCount - 1]};
        const bool IsPartial{dtStatusDetail(PathStatus, DT_PARTIAL_RESULT) || LastPolygon != GoalRef};
        float ClosestGoal[3]{};

        // 부분 경로의 끝점은 투영된 목표를 도달 가능한 마지막 폴리곤에 다시 투영해 구합니다.
        if (IsPartial && dtStatusFailed(mQuery->closestPointOnPoly(LastPolygon, ProjectedGoal, ClosestGoal, nullptr))) {
            return {Engine::ENavigationPathStatus::Failed};
        }

        // 경유점 개수에 여유를 두고, 각 점의 XYZ를 담을 공간을 할당합니다.
        const int MaxPoints{CorridorCount + 2};
        Core::TArray<float> StraightPath{};
        StraightPath.resize(static_cast<size_t>(MaxPoints) * 3);
        int PointCount{};
        // 인접한 폴리곤 사이의 통과 경계를 따라 직선으로 갈 수 있는 구간과 방향 전환점을 구합니다.
        const dtStatus StraightStatus{mQuery->findStraightPath(ProjectedStart, IsPartial ? ClosestGoal : ProjectedGoal, Corridor.data(), CorridorCount, StraightPath.data(), nullptr, nullptr, &PointCount, MaxPoints)};

        if (IsQueryLimitExceeded(StraightStatus)) {
            return {Engine::ENavigationPathStatus::QueryLimitExceeded};
        }

        if (dtStatusFailed(StraightStatus) || PointCount == 0) {
            return {Engine::ENavigationPathStatus::Failed};
        }

        // 완전 경로와 부분 경로의 상태를 기록하고, 경유점을 Macaw 월드 좌표로 되돌립니다.
        Engine::FNavigationPath Result{IsPartial ? Engine::ENavigationPathStatus::Partial : Engine::ENavigationPathStatus::Complete};
        Result.mPoints.reserve(PointCount);

        for (int Index{}; Index < PointCount; ++Index) {
            Result.mPoints.push_back(Engine::FromRecastPosition(StraightPath.data() + Index * 3));
        }

        return Result;
    }

    bool FPImplRecastNavMesh::FindNearestPolygonCenter(const FVector& Location, FVector& OutCenter, const std::function<bool(const FVector&)>& IsUsable) const {
        if (!Location.IsFinite() || !IsUsable) {
            return false;
        }

        struct FTileCandidate {
            const dtMeshTile* mTile{};
            float mDistanceSquared{};
        };

        const FVector Position{Engine::ToRecastPosition(Location)};
        Core::TArray<FTileCandidate> Tiles{};
        for (int Index{}; Index < mMesh->getMaxTiles(); ++Index) {
            const dtMeshTile* Tile{mMesh->getTile(Index)};
            if (Tile == nullptr || Tile->header == nullptr) {
                continue;
            }

            const dtMeshHeader& Bounds{*Tile->header};
            const FVector Closest{std::clamp(Position.x, Bounds.bmin[0], Bounds.bmax[0]), std::clamp(Position.y, Bounds.bmin[1], Bounds.bmax[1]), std::clamp(Position.z, Bounds.bmin[2], Bounds.bmax[2])};
            Tiles.push_back({Tile, (Closest - Position).LengthSquared()});
        }
        std::ranges::sort(Tiles, {}, &FTileCandidate::mDistanceSquared);

        const float QueryPosition[]{Position.x, Position.y, Position.z};
        float BestDistanceSquared{std::numeric_limits<float>::infinity()};
        for (const FTileCandidate& Candidate : Tiles) {
            if (Candidate.mDistanceSquared >= BestDistanceSquared) {
                break;
            }

            const dtMeshTile& Tile{*Candidate.mTile};
            const dtPolyRef Base{mMesh->getPolyRefBase(&Tile)};
            for (int Index{}; Index < Tile.header->offMeshBase; ++Index) {
                const dtPoly& Polygon{Tile.polys[Index]};
                if (Polygon.flags == 0) {
                    continue;
                }

                const dtPolyRef Ref{Base | static_cast<dtPolyRef>(Index)};
                float Projected[3]{};
                if (dtStatusFailed(mQuery->closestPointOnPoly(Ref, QueryPosition, Projected, nullptr))) {
                    continue;
                }

                const float DistanceSquared{(FVector{Projected[0], Projected[1], Projected[2]} - Position).LengthSquared()};
                if (DistanceSquared >= BestDistanceSquared) {
                    continue;
                }

                float Center[3]{};
                dtCalcPolyCenter(Center, Polygon.verts, Polygon.vertCount, Tile.verts);
                float Height{};
                if (dtStatusFailed(mQuery->getPolyHeight(Ref, Center, &Height))) {
                    continue;
                }

                Center[1] = Height;
                const FVector WorldCenter{Engine::FromRecastPosition(Center)};
                if (IsUsable(WorldCenter)) {
                    OutCenter = WorldCenter;
                    BestDistanceSquared = DistanceSquared;
                }
            }
        }

        return std::isfinite(BestDistanceSquared);
    }

    bool FPImplRecastNavMesh::TraceNavigation(const FVector& Start, const FVector& End, float VerticalExtent, float& Fraction, FVector& Normal) const {
        if (!Start.IsFinite() || !End.IsFinite() || !std::isfinite(VerticalExtent) || VerticalExtent <= 0.0f) {
            return false;
        }

        const FVector RecastStart{Engine::ToRecastPosition(Start)};
        const FVector RecastEnd{Engine::ToRecastPosition(End)};
        const float StartPosition[]{RecastStart.x, RecastStart.y, RecastStart.z};
        const float EndPosition[]{RecastEnd.x, RecastEnd.y, RecastEnd.z};
        constexpr float HorizontalExtent{0.01f};
        const float Extents[]{HorizontalExtent, VerticalExtent, HorizontalExtent};
        const dtQueryFilter Filter{};
        dtPolyRef StartRef{};
        float ProjectedStart[3]{};
        bool OverPolygon{};
        const dtStatus NearestStatus{mQuery->findNearestPoly(StartPosition, Extents, &Filter, &StartRef, ProjectedStart, &OverPolygon)};
        if (dtStatusFailed(NearestStatus) || StartRef == 0 || !OverPolygon || !IsWithinProjectionExtent(StartPosition, ProjectedStart, Extents)) {
            return false;
        }

        dtRaycastHit Hit{};
        if (dtStatusFailed(mQuery->raycast(StartRef, ProjectedStart, EndPosition, &Filter, 0, &Hit))) {
            return false;
        }

        const float Length{FVector{End.x - Start.x, End.y - Start.y, 0.0f}.Length()};
        constexpr float PullBack{0.002f};
        Fraction = Hit.t >= 1.0f ? 1.0f : std::max(0.0f, Hit.t - PullBack / std::max(Length, PullBack));
        Normal = Hit.t >= 1.0f ? FVector{} : Engine::FromRecastPosition(Hit.hitNormal);

        return true;
    }

    void FPImplRecastNavMesh::Draw(Engine::FPrimitiveDrawInterface& DrawInterface) const {
        Engine::DrawRecastNavMesh(DrawInterface, *mMesh);
    }

    bool FPImplRecastNavMesh::IsQueryLimitExceeded(dtStatus Status) {
        return dtStatusDetail(Status, DT_BUFFER_TOO_SMALL) || dtStatusDetail(Status, DT_OUT_OF_NODES);
    }

    bool FPImplRecastNavMesh::IsWithinProjectionExtent(const float* Position, const float* Projected, const float* Extents) {
        return std::abs(Projected[0] - Position[0]) <= Extents[0] && std::abs(Projected[1] - Position[1]) <= Extents[1] && std::abs(Projected[2] - Position[2]) <= Extents[2];
    }

    ARecastNavMesh::ARecastNavMesh()
		: mAgentRadius{0.35_m},
		  mAgentHeight{1.8_m},
		  mMaxStepHeight{0.45_m},
		  mMaxSlopeAngle{45_deg},
		  mCellSize{0.2_m},
		  mCellHeight{0.1_m},
		  mTileSizeInCells{64} {
    }

    ARecastNavMesh::~ARecastNavMesh() = default;

    Core::FLength ARecastNavMesh::GetAgentRadius() const {
        return mAgentRadius;
    }

    Core::FLength ARecastNavMesh::GetAgentHeight() const {
        return mAgentHeight;
    }

    Core::FLength ARecastNavMesh::GetMaxStepHeight() const {
        return mMaxStepHeight;
    }

    Core::FAngle ARecastNavMesh::GetMaxSlopeAngle() const {
        return mMaxSlopeAngle;
    }

    Core::FLength ARecastNavMesh::GetCellSize() const {
        return mCellSize;
    }

    Core::FLength ARecastNavMesh::GetCellHeight() const {
        return mCellHeight;
    }

    Int32 ARecastNavMesh::GetTileSizeInCells() const {
        return mTileSizeInCells;
    }

    bool ARecastNavMesh::BuildNavigation(const Core::TArray<FBox>& Bounds, Core::FString& Error) {
        Error.clear();
        const auto* World{GetWorld()};

        if (World == nullptr) {
            Error = "The Recast NavMesh is not registered with a world.";

            return false;
        }

        Engine::FDetourNavMeshPtr Mesh{nullptr, dtFreeNavMesh};

        if (!Bounds.empty() && !Engine::FRecastNavMeshGenerator::Build(*World, *this, Bounds, Mesh, Error)) {
            return false;
        }

        return SetBakedNavMesh(std::move(Mesh), Error);
    }

    bool ARecastNavMesh::PostDuplicate(const CoreUObject::UObject* Source, const CoreUObject::FObjectDuplicationContext* Context) {
        // PIE 에는 복사한 복사본을 넘긴다. 
        if (!Engine::ANavigationData::PostDuplicate(Source, Context)) {
            return false;
        }

        const auto* NavMesh{CoreUObject::Cast<Engine::ARecastNavMesh>(Source)};
        const auto SourceMesh{NavMesh->GetBakedNavMesh()};
        Core::FString Error{};
        if (SourceMesh == nullptr) {
            return SetBakedNavMesh(nullptr, Error);
        }

        Engine::FDetourNavMeshPtr Mesh{dtAllocNavMesh(), dtFreeNavMesh};
        if (Mesh == nullptr || dtStatusFailed(Mesh->init(SourceMesh->getParams()))) {
            return false;
        }

        // 원본 타일을 돌며 복사본에 같은 타일을 추가. 
        for (int Index{}; Index < SourceMesh->getMaxTiles(); ++Index) {
            const auto* Tile{SourceMesh->getTile(Index)};
            if (Tile->header == nullptr) {
                continue;
            }

            if (!AddBakedTile(*Mesh, {Tile->data, static_cast<std::size_t>(Tile->dataSize)}, SourceMesh->getTileRef(Tile), Error)) {
                return false;
            }
        }

        return SetBakedNavMesh(std::move(Mesh), Error);
    }

    Engine::ARecastNavMesh::FBakedNavMesh ARecastNavMesh::GetBakedNavMesh() const {
        return mImpl != nullptr ? mImpl->GetMesh() : Engine::ARecastNavMesh::FBakedNavMesh{};
    }

    bool ARecastNavMesh::SetBakedNavMesh(Engine::ARecastNavMesh::FBakedNavMesh Mesh, Core::FString& Error) {
        if (Mesh == nullptr) {
            mImpl.reset();

            return true;
        }

        auto Impl{std::make_unique<Engine::FPImplRecastNavMesh>(std::move(Mesh), std::max(mAgentRadius.GetBase() * 2.0f, mCellSize.GetBase()), std::max(mMaxStepHeight.GetBase(), mCellHeight.GetBase()))};

        if (!Impl->InitializeQuery()) {
            Error = "Could not initialize the Detour path query.";

            return false;
        }

        mImpl = std::move(Impl);

        return true;
    }

    void ARecastNavMesh::SerializeBakedNavMesh(Serialization::FMemoryArchive& Archive) {
        const auto Existing{GetBakedNavMesh()};
        // Detour 파라미터 로드
        dtNavMeshParams Params{Existing != nullptr ? *Existing->getParams() : dtNavMeshParams{}};
        
        // 1. 헤더 작성 ( NavMesh 의 버전 , Detour 파라미터 ) 
        Uint32 Version{BakedNavMeshVersion};
        Uint32 DetourVersion{DT_NAVMESH_VERSION};
        Uint32 PolyRefSize{sizeof(dtPolyRef)};
        Uint32 TileCount{};

        Archive.Serialize("NavMeshVersion", Version);
        Archive.Serialize("DetourVersion", DetourVersion);
        Archive.Serialize("PolyRefSize", PolyRefSize);
        // 로드할때 
        if (Version != BakedNavMeshVersion || DetourVersion != DT_NAVMESH_VERSION || PolyRefSize != sizeof(dtPolyRef)) {
            Archive.SetError("Unsupported baked NavMesh format");
            return;
        }

        // 타일 원점 저장
        for (float& Coordinate : Params.orig) {
            Archive.Serialize("Origin", Coordinate);
        }

        // 타일 너비, 최대 개수 , 최대 폴리곤 개수 
        Archive.Serialize("TileWidth", Params.tileWidth);
        Archive.Serialize("TileHeight", Params.tileHeight);
        Archive.Serialize("MaxTiles", Params.maxTiles);
        Archive.Serialize("MaxPolygons", Params.maxPolys);

        if (!Archive.IsLoading()) {
            // 타일 개수 세기 
            if (Existing == nullptr) {
                Archive.SetError("Cannot serialize an unbuilt NavMesh");
                return;
            }

            for (int Index{}; Index < Params.maxTiles; ++Index) {
                TileCount += Existing->getTile(Index)->header != nullptr;
            }

            Archive.Serialize("TileCount", TileCount);

            // 타일 개수 쓰기 
            for (int Index{}; Index < Params.maxTiles; ++Index) {
                const auto* Tile{Existing->getTile(Index)};
                if (Tile->header != nullptr) {
                    Uint32 Size{static_cast<Uint32>(Tile->dataSize)};
                    Archive.Serialize("TileSize", Size);
                    Archive.WriteBytes({Tile->data, Size});
                }
            }
            
            // write 완료 
            return;
        }

        // 여기부터는 로드 
        Archive.Serialize("TileCount", TileCount);
        const auto MaxTiles{static_cast<Uint32>(Params.maxTiles)};
        const auto MaxPolygons{static_cast<Uint32>(Params.maxPolys)};

        // 유효성 검사 
        if (Archive.HasError() || Params.tileWidth <= 0.0f || Params.tileHeight <= 0.0f || MaxTiles > MaxBakedTiles || !std::has_single_bit(MaxTiles) || !std::has_single_bit(MaxPolygons) || std::bit_width(MaxTiles) + std::bit_width(MaxPolygons) > MaxTileAndPolyBits + 2 || TileCount == 0 || TileCount > MaxTiles || TileCount > Archive.GetRemainingBytes() / (sizeof(Uint32) + sizeof(dtMeshHeader))) {
            Archive.SetError("Invalid baked NavMesh parameters");
            return;
        }

		// Detour NavMesh 생성
        Engine::FDetourNavMeshPtr Mesh{dtAllocNavMesh(), dtFreeNavMesh};
        if (Mesh == nullptr || dtStatusFailed(Mesh->init(&Params))) {
            Archive.SetError("Cannot initialize the baked Detour NavMesh");
            return;
        }

        Core::FString Error{};

        // 타일 읽기
        for (Uint32 Index{}; Index < TileCount; ++Index) {
            Uint32 Size{};
            Archive.Serialize("TileSize", Size);
            const auto Bytes{Archive.ReadBytes(Size)};
            if (Archive.HasError() || !ValidateTile(Bytes, Params)) {
                Archive.SetError("Invalid baked Detour tile");
                return;
            }

            if (!AddBakedTile(*Mesh, Bytes, 0, Error)) {
                Archive.SetError(Error);
                return;
            }
        }

        if (!SetBakedNavMesh(std::move(Mesh), Error)) {
            Archive.SetError(Error);
        }
    }

    Engine::FNavigationPath ARecastNavMesh::FindPath(const FVector& Start, const FVector& Goal) const {
        return mImpl != nullptr ? mImpl->FindPath(Start, Goal) : Engine::FNavigationPath{};
    }

    bool ARecastNavMesh::FindNearestPolygonCenter(const FVector& Location, FVector& OutCenter, const std::function<bool(const FVector&)>& IsUsable) const {
        return mImpl != nullptr && mImpl->FindNearestPolygonCenter(Location, OutCenter, IsUsable);
    }

    bool ARecastNavMesh::TraceNavigation(const FVector& Start, const FVector& End, float VerticalExtent, float& Fraction, FVector& Normal) const {
        return mImpl != nullptr && mImpl->TraceNavigation(Start, End, VerticalExtent, Fraction, Normal);
    }

    void ARecastNavMesh::DrawNavigation(Engine::FPrimitiveDrawInterface& DrawInterface) const {
        if (mImpl != nullptr) {
            mImpl->Draw(DrawInterface);
        }
    }

}
