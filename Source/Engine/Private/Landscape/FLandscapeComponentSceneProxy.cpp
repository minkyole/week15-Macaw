#include "Engine/Landscape/FLandscapeComponentSceneProxy.h"
#include "Engine/Landscape/ULandscapeComponent.h"
#include "Asset/UStaticMesh.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "PhysicsRuntime/UBodySetup.h"

#include <bit>
#include <mutex>
#include <utility>

using namespace Engine;

/** @brief 프록시가 공유할 타일 격자 메시를 생성하는 내부 구현입니다. */
namespace {
    constexpr Uint32 MaxLandscapeQuads{1024};

    /**
     * @brief 원점을 첫 모서리로 하는 타일용 평면 격자와 UV를 만듭니다.
     * @param[in] BaseQuads 타일 크기를 정하는 원본 쿼드 수입니다.
     * @param[in] GridQuads 각 LOD의 한 변 쿼드 수입니다.
     * @param[in] SetTessFlag 홀이 있는 쿼드에 사용할 PhysX 대각선 방향입니다.
     * @param[in] QuadHoleMasks 원본 해상도 격자에 적용할 쿼드별 홀 비트입니다.
     * @param[in] OmitHoles 피킹용 격자에서 홀 삼각형을 제외할지 지정합니다.
     * @return 각 쿼드를 위쪽을 향하는 삼각형 두 개로 나눈 메시 데이터입니다.
     */
    Asset::FMeshData BuildGrid(Uint32 BaseQuads, Uint32 GridQuads, bool SetTessFlag, std::span<const Uint8> QuadHoleMasks, bool OmitHoles) {
        // 타일 크기는 고정하고 LOD에 따라 정점 간격을 조절합니다.
        const float TileWidth{Engine::LandscapeQuadSize.GetBase() * static_cast<float>(BaseQuads)};
        const float VertexSpacing{TileWidth / static_cast<float>(GridQuads)};
        const Uint32 Side{GridQuads + 1u};
        const Uint32 VertexCount{Side * Side};
        const float UVScale{1.0f / static_cast<float>(GridQuads)};

        Asset::FMeshData Mesh{};
        auto& Positions{Mesh.GetPositions()};
        auto& Indices{Mesh.GetIndices()};
        auto& UVs{Mesh.GetUVChannels().emplace_back()};

        Positions.reserve(VertexCount);
        UVs.reserve(VertexCount);
        Indices.reserve(6u * GridQuads * GridQuads);
        Mesh.GetNormals().assign(VertexCount, {0.0f, 0.0f, 1.0f});
        Mesh.GetTangents().assign(VertexCount, {1.0f, 0.0f, 0.0f, 1.0f});

        // 마지막 행과 열은 모든 LOD에서 정확히 타일 끝에 놓습니다.
        for (Uint32 Y{}; Y < Side; ++Y) {
            const float PositionY{Y == GridQuads ? TileWidth : VertexSpacing * static_cast<float>(Y)};
            for (Uint32 X{}; X < Side; ++X) {
                const float PositionX{X == GridQuads ? TileWidth : VertexSpacing * static_cast<float>(X)};
                Positions.emplace_back(PositionX, PositionY, 0.0f);
                UVs.emplace_back(UVScale * static_cast<float>(X), UVScale * static_cast<float>(Y));
            }
        }

        // 기본 Plane과 같은 정점 순서로 각 Quad를 위쪽을 향하는 삼각형 두 개로 나눕니다.
        for (Uint32 Y{}; Y < GridQuads; ++Y) {
            for (Uint32 X{}; X < GridQuads; ++X) {
                const Uint32 A{Y * Side + X};
                const Uint32 B{A + 1};
                const Uint32 D{A + Side};
                const Uint32 C{D + 1};
                const Uint8 HoleMask{QuadHoleMasks.empty() ? Uint8{0} : QuadHoleMasks[Y * GridQuads + X]};
                const bool UseDefaultDiagonal{SetTessFlag || HoleMask == 0};
                const Uint8 OmittedFaces{OmitHoles ? HoleMask : Uint8{0}};
                if ((OmittedFaces & PhysicsRuntime::HeightFieldTriangle1Hole) == 0) {
                    Indices.insert(Indices.end(), {UseDefaultDiagonal ? A : B, UseDefaultDiagonal ? B : C, UseDefaultDiagonal ? C : D});
                }
                if ((OmittedFaces & PhysicsRuntime::HeightFieldTriangle0Hole) == 0) {
                    Indices.insert(Indices.end(), {A, UseDefaultDiagonal ? C : B, D});
                }
            }
        }

        return Mesh;
    }

    std::shared_ptr<Asset::UStaticMesh> CreateLandscapeGrid(Uint32 BaseQuads, Uint32 GridQuads, bool SetTessFlag = true, std::span<const Uint8> QuadHoleMasks = {}, bool OmitHoles = true) {
        auto Data{BuildGrid(BaseQuads, GridQuads, SetTessFlag, QuadHoleMasks, OmitHoles)};
        if (Data.GetIndices().empty()) {
            return {};
        }

        std::shared_ptr<Asset::UStaticMesh> Mesh{CoreUObject::NewObject<Asset::UStaticMesh>()};
        if (Mesh == nullptr || !Mesh->SetMeshData(std::move(Data))) {
            return {};
        }

        // 지형은 타일별 격자 LOD를 따로 고르므로 메시 단순화 LOD를 만들지 않습니다.
        Mesh->SetGeneratedLodsEnabled(false);

        return Mesh;
    }

}

std::shared_ptr<Asset::UStaticMesh> Engine::AcquireLandscapeGrid(Uint32 Quads, bool SetTessFlag, std::span<const Uint8> QuadHoleMasks) {
    if (Quads == 0u || Quads > MaxLandscapeQuads) {
        return {};
    }
    if (!QuadHoleMasks.empty()) {
        return QuadHoleMasks.size() == static_cast<Index_t>(Quads) * Quads ? CreateLandscapeGrid(Quads, Quads, SetTessFlag, QuadHoleMasks) : nullptr;
    }

    static Core::TMap<Uint32, std::weak_ptr<Asset::UStaticMesh>> Grids{};
    static std::mutex Mutex{};
    const std::lock_guard Lock{Mutex};

    auto& CachedGrid{Grids[Quads]};
    if (auto Existing{CachedGrid.lock()}; Existing != nullptr) {
        return Existing;
    }

    // 기존 호출은 원본 해상도의 LOD 0 메시를 공유합니다.
    auto Mesh{CreateLandscapeGrid(Quads, Quads)};
    CachedGrid = Mesh;
    return Mesh;
}

std::shared_ptr<Asset::UStaticMesh> Engine::CreateLandscapeSurfaceGrid(Uint32 Quads, std::span<const Uint8> QuadHoleMasks) {
    if (Quads == 0u || Quads > MaxLandscapeQuads || QuadHoleMasks.size() != static_cast<Index_t>(Quads) * Quads) {
        return {};
    }

    return CreateLandscapeGrid(Quads, Quads, false, QuadHoleMasks, false);
}

std::shared_ptr<const Engine::FLandscapeGridLods> Engine::AcquireLandscapeGridLods(Uint32 BaseQuads) {
    auto BaseGrid{AcquireLandscapeGrid(BaseQuads)};
    if (BaseGrid == nullptr) {
        return {};
    }

    static Core::TMap<Uint32, std::weak_ptr<const FLandscapeGridLods>> LodsByBaseQuads{};
    static std::mutex Mutex{};
    const std::lock_guard Lock{Mutex};

    auto& CachedLods{LodsByBaseQuads[BaseQuads]};
    if (auto Existing{CachedLods.lock()}; Existing != nullptr) {
        return Existing;
    }

    auto Lods{std::make_shared<FLandscapeGridLods>()};
    Lods->push_back({BaseQuads, std::move(BaseGrid)});

    const Uint32 BaseVertexCount{BaseQuads + 1u};
    if (std::has_single_bit(BaseVertexCount)) {
        // 정점 수를 절반으로 줄이고 1을 빼서 각 LOD의 쿼드 수를 구합니다.
        for (Uint32 VertexCount{BaseVertexCount / 2u}; VertexCount >= 2u; VertexCount /= 2u) {
            const Uint32 GridQuads{VertexCount - 1u};
            auto Mesh{CreateLandscapeGrid(BaseQuads, GridQuads)};
            if (Mesh == nullptr) {
                return {};
            }

            Lods->push_back({GridQuads, std::move(Mesh)});
        }
    }

    // 모든 메시가 준비된 목록만 캐시에 공개합니다.
    CachedLods = Lods;
    return Lods;
}

FLandscapeComponentSceneProxy::FLandscapeComponentSceneProxy(
    std::shared_ptr<Asset::UStaticMesh> Grid, std::shared_ptr<Asset::UTexture2D> Heightmap,
    const FVector2& HeightmapOrigin, const FLandscapeHeightEncoding& HeightEncoding,
    std::shared_ptr<const FLandscapeGridLods> GridLods, const FLandscapeTileLocation& TileLocation,
    FLandscapeHoleMask HoleMask, const FLandscapeWeightmapData& WeightmapData)
    : mGrid{std::move(Grid)},
      mHeightmap{std::move(Heightmap)},
      mHeightmapOrigin{HeightmapOrigin},
      mHeightEncoding{HeightEncoding},
      mGridLods{std::move(GridLods)},
      mTileLocation{TileLocation},
      mHoleMask{std::move(HoleMask)},
      mWeightmapData{WeightmapData} {
}

EVertexFactoryType FLandscapeComponentSceneProxy::GetVertexFactoryType() const {
    return EVertexFactoryType::Landscape;
}

Asset::UTexture2D* FLandscapeComponentSceneProxy::GetHeightmap() const {
    return mHeightmap.get();
}

const FVector2& FLandscapeComponentSceneProxy::GetHeightmapOrigin() const {
    return mHeightmapOrigin;
}

const Engine::FLandscapeHeightEncoding& FLandscapeComponentSceneProxy::GetHeightEncoding() const {
    return mHeightEncoding;
}

const Engine::FLandscapeWeightmapData& FLandscapeComponentSceneProxy::GetWeightmapData() const {
    return mWeightmapData;
}
