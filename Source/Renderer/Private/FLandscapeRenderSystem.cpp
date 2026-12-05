#include "FLandscapeRenderSystem.h"

#include "Asset/UStaticMesh.h"
#include "Engine/FSceneView.h"
#include "Engine/Landscape/FLandscapeComponentSceneProxy.h"
#include "FScene.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>

namespace Renderer {

    float FLandscapeRenderSystem::ComputeLandscapeLod(const Engine::FLandscapeComponentSceneProxy& Proxy, const Engine::FSceneView& View) const {
        const auto* GridLods{Proxy.GetGridLods()};
        if (GridLods == nullptr || GridLods->size() <= 1u) {
            return 0.0f;
        }

        const float MaxLod{static_cast<float>(GridLods->size() - 1u)};
        const FBox& Bounds{Proxy.mBounds};
        const FVector Center{(Bounds.mMinimum + Bounds.mMaximum) * 0.5f};
        const float Radius{(Bounds.mMaximum - Center).Length()};
        const float ProjectionScale{std::max(View.mProjection(0, 0), View.mProjection(1, 1))};

        // 원근 뷰에서는 거리가 멀수록 작게 보입니다. 정사영 뷰는 투영 행렬로 크기를 결정합니다.
        const float Distance{View.mOrthographic ? 1.0f : std::max((Center - View.mLocation).Length(), 1.0f)};
        const float ScreenSize{std::max(Radius * ProjectionScale / Distance, 0.000001f)};

        // 화면 크기가 절반으로 줄 때마다 LOD가 한 단계 증가합니다.
        constexpr float Lod0ScreenSize{1.0f};
        const float Lod{std::log2(Lod0ScreenSize / ScreenSize)};
        return std::clamp(Lod, 0.0f, MaxLod);
    }

    FLandscapeViewLods FLandscapeRenderSystem::PrepareView(const FScene& Scene, const Engine::FSceneView& View, ID3D11Device* Device) {
        using FTileCoord = std::pair<std::int64_t, std::int64_t>;
        using FTilesByCoord = std::map<FTileCoord, Core::FGuid>;

        FLandscapeViewLods Result{};
        Core::TMap<Core::FGuid, FTilesByCoord, Core::FGuidHash> TilesByLandscape{};
        Core::TArray<Core::FGuid> ShadowCasters{};

        // 컬링 전에 내부 LOD를 모두 결정해야 화면 밖 이웃도 에지 계산에 참여합니다.
        // 장면 전체 대신 지형 목록만 돌아, 지형이 없는 장면에서는 순회 비용이 없습니다.
        const auto& Primitives{Scene.GetPrimitives()};

        for (const Index_t PrimitiveIndex : Scene.GetLandscapePrimitives()) {
            const auto& Proxy{*Primitives[PrimitiveIndex].mProxy};
            const auto& Landscape{static_cast<const Engine::FLandscapeComponentSceneProxy&>(Proxy)};
            const auto& Location{Landscape.GetTileLocation()};
            FLandscapeTileLod TileLod{ComputeLandscapeLod(Landscape, View)};

            if (const Index_t MeshLod{TileLod.GetMeshLod()}; MeshLod > 0u) {
                const auto& Mesh{(*Landscape.GetGridLods())[MeshLod].mMesh};
                if (Mesh == nullptr || (!Mesh->HasResources() && !Mesh->CreateResources(Device))) {
                    TileLod.mInteriorLod = 0.0f;
                }
            }

            const Uint32 BaseVertexCount{Location.mBaseQuads + 1u};
            if (BaseVertexCount >= 4u && std::has_single_bit(BaseVertexCount)) {
                // 64개 정점은 마지막 2개 정점까지 줄어들므로 최대 LOD는 5입니다.
                TileLod.mBaseQuads = Location.mBaseQuads;
                TileLod.mMaxLod = static_cast<Uint32>(std::bit_width(BaseVertexCount) - 2);

                if (Location.mLandscapeId.IsValid()) {
                    TilesByLandscape[Location.mLandscapeId].emplace(FTileCoord{Location.mTileX, Location.mTileY}, Proxy.mId);
                }
            }

            // 이웃이 없는 에지는 타일 내부와 같은 LOD로 모핑합니다.
            TileLod.mEdgeLods.fill(TileLod.mInteriorLod);
            Result.mByComponent.emplace(Proxy.mId, TileLod);

            if (Proxy.mCastShadow) {
                ShadowCasters.push_back(Proxy.mId);
            }
        }

        constexpr Core::TStaticArray<FTileCoord, 4> EdgeOffsets{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
        for (const auto& LandscapeEntry : TilesByLandscape) {
            const auto& Tiles{LandscapeEntry.second};

            for (const auto& [Coord, ComponentId] : Tiles) {
                auto& TileLod{Result.mByComponent.at(ComponentId)};

                for (Index_t Edge{}; Edge < EdgeOffsets.size(); ++Edge) {
                    const auto [OffsetX, OffsetY]{EdgeOffsets[Edge]};
                    const auto Neighbor{Tiles.find({Coord.first + OffsetX, Coord.second + OffsetY})};
                    if (Neighbor == Tiles.end()) {
                        continue;
                    }

                    const auto& NeighborLod{Result.mByComponent.at(Neighbor->second)};
                    if (TileLod.mBaseQuads == NeighborLod.mBaseQuads) {
                        // 양쪽이 같은 두 실수 LOD의 최댓값을 사용합니다.
                        TileLod.mEdgeLods[Edge] = std::max(TileLod.mInteriorLod, NeighborLod.mInteriorLod);
                    }
                }
            }
        }

        // 에지 계산까지 끝난 상태로 컴포넌트마다 그림자 LOD를 비교합니다.
        // 한 컴포넌트의 LOD가 바뀌어도 그 컴포넌트를 그리는 그림자 타일만 다시 그리도록 리비전을 컴포넌트별로 둡니다.
        // LOD는 카메라 거리의 연속 함수라 카메라가 움직이면 매 프레임 조금씩 바뀝니다. 언리얼 LandscapeRender.cpp의 ShouldInvalidateShadows처럼
        // 마지막으로 그림자를 무효화한 LOD에서 충분히 멀어졌을 때만 리비전을 올리고, 그 사이에는 그때 그린 그림자 깊이를 그대로 씁니다.
        constexpr float ShadowLodTolerance{0.25f};
        const auto MovedPastTolerance{[](const FLandscapeTileLod& Last, const FLandscapeTileLod& Current) {
            if (Last.mBaseQuads != Current.mBaseQuads || Last.mMaxLod != Current.mMaxLod) {
                return true;
            }

            float Drift{std::abs(Last.mInteriorLod - Current.mInteriorLod)};

            for (Index_t Edge{}; Edge < Current.mEdgeLods.size(); ++Edge) {
                Drift = std::max(Drift, std::abs(Last.mEdgeLods[Edge] - Current.mEdgeLods[Edge]));
            }

            return Drift >= ShadowLodTolerance;
        }};

        for (const Core::FGuid& ComponentId : ShadowCasters) {
            const FLandscapeTileLod& TileLod{Result.mByComponent.at(ComponentId)};
            FLandscapeShadowState& State{mCasterShadowStates[ComponentId]};

            if (!State.mRevision.IsValid() || MovedPastTolerance(State.mLod, TileLod)) {
                State.mLod = TileLod;
                State.mRevision = Core::FRevision::Next();
            }
        }

        // 제거되었거나 더 이상 그림자를 드리우지 않는 컴포넌트의 상태는 지웁니다.
        if (mCasterShadowStates.size() != ShadowCasters.size()) {
            std::erase_if(mCasterShadowStates, [&Result](const auto& Entry) {
                return !Result.mByComponent.contains(Entry.first);
            });
        }

        Result.mShadowStates = &mCasterShadowStates;
        return Result;
    }

}
