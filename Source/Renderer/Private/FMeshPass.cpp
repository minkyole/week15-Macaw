/**
 * @file FMeshPass.cpp
 * @brief 장면 프리미티브를 선별해 정렬된 메시 드로 목록을 만드는 메시 패스의 기반 클래스입니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "FMeshPass.h"
#include "FMeshPassParameters.h"

#include "FViewVisibility.h"
#include "FLandscapeViewLods.h"
#include "FScene.h"
#include "FScenePrimitive.h"
#include "FVertexFactory.h"
#include "Engine/FSkeletalMeshSceneProxy.h"
#include "Asset/UMaterial.h"
#include "Asset/UStaticMesh.h"
#include "Asset/USkeletalMesh.h"
#include "Core/Math/FBox.h"
#include "Core/Math/FVector.h"
#include "Core/Math/FVector4.h"
#include "Engine/FSceneViewFamily.h"
#include "Engine/Landscape/FLandscapeComponentSceneProxy.h"
#include "Engine/Particles/FParticleRenderData.h"
#include "Renderer/Renderer.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace Renderer {

    float FMeshPass::GetTextureScreenSize(const Engine::FSceneViewFamily& Family, const FBox& Bounds) {
        const auto& View{Family.mView};
        const FVector Center{(Bounds.mMinimum + Bounds.mMaximum) * 0.5f};
        const float Radius{(Bounds.mMaximum - Bounds.mMinimum).Length() * 0.5f};
        const float Scale{std::abs(View.mProjection(1, 1)) * View.mSize.y};
        const float Depth{View.mOrthographic ? 1.0f : std::max((Center - View.mLocation).Dot(View.mForward) - Radius, 0.01f)};

        return std::max(Radius * Scale / Depth, 1.0f);
    }

    /**
     * @brief 파이프라인 조회와 메시 자원 생성에 사용할 렌더러 의존성을 보관합니다.
     */
    Renderer::FMeshPass::FMeshPass(Renderer::FRenderer& Renderer, ID3D11Device* Device, ID3D11DeviceContext* Context, const Core::TStaticArray<std::unique_ptr<Asset::UStaticMesh>, 3>& Meshes)
		: mRenderer{&Renderer},
		  mDevice{Device},
		  mContext{Context},
		  mMeshes{&Meshes} {
    }

    /**
     * @brief 객체 수명을 끝냅니다.
     */
    Renderer::FMeshPass::~FMeshPass() = default;

    /**
     * @brief 경계 상자의 8개 꼭짓점이 모두 같은 클립 평면 밖에 있지 않은지 검사합니다. 같은 행렬로 여러 번 물을 때는 FViewFrustum을 한 번 만들어 씁니다.
     */
    bool Renderer::FMeshPass::IsVisible(const FMatrix& ViewProjection, const FBox& Bounds) {
        return Renderer::FViewFrustum{ViewProjection}.Intersects(Bounds);
    }

    /**
     * @brief 경계 중심을 클립 공간으로 옮긴 w, 즉 카메라 앞쪽 거리입니다. 직교 투영에서는 모두 1이라 정렬에 영향을 주지 않습니다.
     */
    float Renderer::FMeshPass::GetViewDepth(const FMatrix& ViewProjection, const FBox& Bounds) {
        const FVector Center{(Bounds.mMinimum + Bounds.mMaximum) * 0.5f};

        return (FVector4{Center, 1.0f} * ViewProjection).w;
    }

    /**
     * @brief 그룹의 화면 오차 범위에 들어오는 가장 거친 LOD를 고릅니다.
     */
    Index_t Renderer::FMeshPass::SelectLod(const Renderer::FScenePrimitive& Primitive, const Asset::UStaticMesh& Mesh, const Engine::FSceneViewFamily& Family) const {
        const Uint32 LodCount{Mesh.GetLodCount()};
        if (Family.mForcedMeshLod != InvalidIndex) {
            return std::min<Index_t>(Family.mForcedMeshLod, LodCount - 1);
        }

        if (LodCount <= 1 || mRenderer == nullptr || !mRenderer->IsMeshLodEnabled()) {
            return 0;
        }

        const float AllowedPixelError{Asset::GetMeshLodPreset(Mesh.GetLodGroup()).mPixelError};
        const Engine::FSceneView& View{Family.mView};
        const FBox& Bounds{Primitive.mProxy->mBounds};
        const FVector Center{(Bounds.mMinimum + Bounds.mMaximum) * 0.5f};
        const float Radius{(Bounds.mMaximum - Bounds.mMinimum).Length() * 0.5f};

        // 투영 행렬 (1,1)은 cot(세로 시야각/2)이므로 거리 Distance에서 월드 1단위는 (1,1) × 화면 높이/2 ÷ Distance 픽셀입니다. 직교 투영은 거리와 무관합니다.
        const bool Perspective{View.mProjection(2, 3) != 0.0f};
        const float Distance{std::max((Center - View.mLocation).Length() - Radius, 0.01f)};
        const float PixelsPerUnit{View.mProjection(1, 1) * 0.5f * View.mSize.y / (Perspective ? Distance : 1.0f)};

        // 메시 오차는 로컬 단위이므로 월드 행렬의 가장 큰 축 배율을 곱합니다.
        const FMatrix& World{Primitive.mObjectConstants.mWorld};
        float Scale{};

        for (Index_t Row{}; Row < 3; ++Row) {
            Scale = std::max(Scale, FVector{World(Row, 0), World(Row, 1), World(Row, 2)}.Length());
        }

        for (Index_t Lod{LodCount - 1}; Lod > 0; --Lod) {
            if (Mesh.GetLodError(Lod) * Scale * PixelsPerUnit <= AllowedPixelError) {
                return Lod;
            }
        }

        return 0;
    }

    /**
     * @brief SubMesh가 이번 프레임에 천 결과로 그려야 하는 천 섹션인지 검사합니다.
     */
    Index_t Renderer::FMeshPass::GetClothAssetIndex(const Renderer::FScenePrimitive& Primitive, Index_t SubMeshIndex) {
        const auto* Skinned{Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(*Primitive.mProxy)};
        const Asset::USkeletalMesh* SkeletalMesh{Skinned != nullptr ? Skinned->GetSkeletalMesh() : nullptr};

        if (SkeletalMesh == nullptr || Primitive.mClothResources.empty() || !SkeletalMesh->HasClothVertices()) {
            return InvalidIndex;
        }

        const Asset::FClothingSectionData* SectionData{SkeletalMesh->GetSectionClothingData(SubMeshIndex)};

        if (SectionData == nullptr || !SectionData->IsValid() || !Primitive.mClothResources.contains(SectionData->mCorrespondClothAssetIndex)) {
            return InvalidIndex;
        }

        return SectionData->mCorrespondClothAssetIndex;
    }

    /**
     * @brief 패스 정책으로 프리미티브를 선별하고 파이프라인·머티리얼·메시 순으로 정렬된 드로 목록을 만듭니다.
     */
    bool Renderer::FMeshPass::BuildCommands(const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const FMatrix& ViewProjection, const FLandscapeViewLods* LandscapeLods, const FDirectionalShadowCull* DirectionalShadowCull, Core::TArray<Renderer::FMeshDrawCommand>& Commands, Uint32& Primitives, Renderer::EShadowCasterMobility CasterMobility, const Core::TArray<Index_t>* Candidates, bool CandidatesCulled) {
        Commands.clear();

        Primitives = 0;

        if (!BeginCommands(Family)) {
            return false;
        }

        Commands.reserve(Candidates != nullptr ? Candidates->size() : Scene.GetPrimitives().size());

        // 카메라 뷰를 그리는 패스는 뷰마다 한 번 판정한 결과(절두체·HZB)를 쓰고, 그림자처럼 다른 시점은 여기서 절두체만 판정합니다.
        const Renderer::FViewVisibility* Visibility{GetType() != Renderer::EMeshPass::ShadowDepth && DirectionalShadowCull == nullptr && mRenderer != nullptr ? mRenderer->GetActiveVisibility() : nullptr};
        if (Visibility != nullptr && !Visibility->Matches(ViewProjection)) {
            Visibility = nullptr;
        }

        const Renderer::FViewFrustum Frustum{ViewProjection};

        const auto AddPrimitive{[&](const Renderer::FScenePrimitive& Primitive) {
            // 정적·움직이는 캐스터 패스는 대부분이 반대쪽 캐스터이므로 이 검사로 먼저 걸러 가상 호출을 줄입니다.
            if (CasterMobility != Renderer::EShadowCasterMobility::All && Renderer::FScene::IsMovableCaster(Primitive) != (CasterMobility == Renderer::EShadowCasterMobility::Movable)) {
                return;
            }

            if (Primitive.mProxy->mText.has_value() || Primitive.mProxy->mSprite.has_value() || !Includes(Primitive, Family)) {
                return;
            }

            const FBox& Bounds{Primitive.mProxy->mBounds};
            const bool Visible{Visibility != nullptr || CandidatesCulled || (DirectionalShadowCull != nullptr ? DirectionalShadowCull->Intersects(Bounds, Primitive.mProxy->mCastFarShadow) : Frustum.Intersects(Bounds))};
            if (!Visible) {
                return;
            }

            Asset::UStaticMesh* Mesh{Primitive.mProxy->mMesh != nullptr ? Primitive.mProxy->mMesh.Get() : (*mMeshes)[static_cast<Index_t>(Primitive.mProxy->mPrimitive)].get()};

            const auto& Proxy{*Primitive.mProxy};
            const FLandscapeTileLod* TileLod{};

            if (LandscapeLods != nullptr && Proxy.GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape) {
                const auto& Landscape{static_cast<const Engine::FLandscapeComponentSceneProxy&>(Proxy)};
                const auto* GridLods{Landscape.GetGridLods()};
                TileLod = LandscapeLods->Find(Proxy.mId);
                const Index_t MeshLod{TileLod != nullptr ? TileLod->GetMeshLod() : 0u};

                // 각 패스의 AddCommands()는 여기서 선택한 메시의 인덱스 범위를 사용합니다.
                if (GridLods != nullptr && MeshLod > 0u && MeshLod < GridLods->size()) {
                    Mesh = (*GridLods)[MeshLod].mMesh.get();
                }
            }

            const auto* Skinned{Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(*Primitive.mProxy)};
            Asset::USkeletalMesh* SkeletalMesh{Skinned != nullptr ? Skinned->GetSkeletalMesh() : nullptr};
            // 공유 형상 버퍼 외에 스킨 정점 버퍼도 같은 장치에서 준비합니다.
            if (SkeletalMesh != nullptr && (!Primitive.mSkinBuffer.IsCreated() || !SkeletalMesh->CreateResources(mDevice))) {
                return;
            }

            if (Mesh == nullptr || (!Mesh->HasResources() && !Mesh->CreateResources(mDevice)) || !Primitive.mObjectBuffer.IsCreated()) {
                return;
            }

            // 공유 메시 버퍼 외에 높이맵처럼 정점 처리 방식에 따라 필요한 GPU 리소스를 준비합니다.
            if (!Renderer::FVertexFactory::Get(Proxy.GetVertexFactoryType()).CreateResources(mDevice, Proxy)) {
                return;
            }

            const auto PreviousCount{Commands.size()};
            AddCommands(Primitive, *Mesh, Family, Commands, nullptr);

            const float ViewDepth{GetViewDepth(ViewProjection, Bounds)};

            for (Index_t CommandIndex{PreviousCount}; CommandIndex < Commands.size(); ++CommandIndex) {
                Commands[CommandIndex].mLandscapeLod = TileLod;
                Commands[CommandIndex].mViewDepth = ViewDepth;
            }

            if (Commands.size() != PreviousCount) {
                ++Primitives;
            }
        }};

        const auto AddAnyPrimitive{[&](const Renderer::FScenePrimitive& Primitive) {
            if (Primitive.mProxy->mParticles != nullptr) {
                if (GetType() != Renderer::EMeshPass::ShadowDepth && Includes(Primitive, Family)) {
                    AddParticleCommands(Primitive, Family, ViewProjection, Commands, Primitives);
                }

                return;
            }

            AddPrimitive(Primitive);
        }};

        // 뷰 판정 결과는 장면 배열 순서를 지키므로 전체를 도는 경우와 같은 순서로 명령이 쌓입니다.
        if (Visibility != nullptr) {
            const auto& ScenePrimitives{Scene.GetPrimitives()};

            for (const Index_t Index : Visibility->GetDrawnPrimitives()) {
                AddAnyPrimitive(ScenePrimitives[Index]);
            }
        } else if (Candidates != nullptr) {
            // 점·스포트 광원 타일은 광원 구와 겹치는 캐스터 후보만 봅니다. 후보는 오름차순이라 명령 순서가 장면 전체를 돌 때와 같습니다.
            const auto& ScenePrimitives{Scene.GetPrimitives()};

            for (const Index_t Index : *Candidates) {
                AddAnyPrimitive(ScenePrimitives[Index]);
            }
        } else if (CasterMobility == Renderer::EShadowCasterMobility::Movable) {
            // 움직이는 캐스터 패스는 장면 대부분인 정적 캐스터를 건너뛰고 미리 모은 목록만 돕니다.
            const auto& ScenePrimitives{Scene.GetPrimitives()};

            for (const Index_t Index : Scene.GetMovableCasters()) {
                AddAnyPrimitive(ScenePrimitives[Index]);
            }
        } else {
            for (const Renderer::FScenePrimitive& Primitive : Scene.GetPrimitives()) {
                AddAnyPrimitive(Primitive);
            }
        }

        if (GetType() == Renderer::EMeshPass::TranslucencyMeshPass) {
            return true;
        }

        std::stable_sort(Commands.begin(), Commands.end(), [](const Renderer::FMeshDrawCommand& First, const Renderer::FMeshDrawCommand& Second) {
            const std::less<const void*> Less{};

            if (First.mPipeline != Second.mPipeline) {
                return Less(First.mPipeline, Second.mPipeline);
            }

            if (First.mMaterial != Second.mMaterial) {
                return Less(First.mMaterial, Second.mMaterial);
            }

            if (First.mMesh != Second.mMesh) {
                return Less(First.mMesh, Second.mMesh);
            }

            if (First.mFirstIndex != Second.mFirstIndex) {
                return First.mFirstIndex < Second.mFirstIndex;
            }

            if (First.mIndexCount != Second.mIndexCount) {
                return First.mIndexCount < Second.mIndexCount;
            }

            // 상태가 같아 한 번의 인스턴스 드로로 묶이는 구간 안에서는 가까운 것부터 그려 깊이 테스트로 가려진 픽셀을 버리게 합니다.
            return First.mViewDepth < Second.mViewDepth;
        });

        return true;
    }

    Asset::UMaterial* Renderer::FMeshPass::ResolveMaterial(const Renderer::FScenePrimitive& Primitive, Index_t MaterialIndex, Asset::UMaterial* Default, const Engine::FParticleMeshBatch* ParticleBatch) {
        if (ParticleBatch == nullptr && Primitive.mProxy->mMaterial != nullptr) {
            return Primitive.mProxy->mMaterial.Get();
        }

        const auto& Slots{ParticleBatch != nullptr ? ParticleBatch->mMaterials : Primitive.mProxy->mMaterials};
        Asset::UMaterial* SlotMaterial{MaterialIndex < Slots.size() ? Slots[MaterialIndex].Get() : nullptr};

        return SlotMaterial != nullptr ? SlotMaterial : Default;
    }

    void Renderer::FMeshPass::AddParticleCommands(const Renderer::FScenePrimitive& Primitive, const Engine::FSceneViewFamily& Family, const FMatrix& ViewProjection, Core::TArray<Renderer::FMeshDrawCommand>& Commands, Uint32& Primitives) {
        Core::TArray<Renderer::FMeshDrawCommand> Sections{};
        const Renderer::FViewFrustum Frustum{ViewProjection};
        const auto Visible{[&Frustum](const Engine::FParticleMeshInstance& Instance) {
            return Frustum.Intersects(Instance.mBounds);
        }};

        for (const Engine::FParticleMeshBatch& Batch : Primitive.mProxy->mParticles->mMeshes) {
            Asset::UStaticMesh* Mesh{Batch.mMesh.Get()};
            const auto First{std::ranges::find_if(Batch.mInstances, Visible)};

            if (First == Batch.mInstances.end() || Mesh == nullptr || (!Mesh->HasResources() && !Mesh->CreateResources(mDevice))) {
                continue;
            }

            Sections.clear();
            AddCommands(Primitive, *Mesh, Family, Sections, &Batch);

            if (Sections.empty()) {
                continue;
            }

            for (auto Instance{First}; Instance != Batch.mInstances.end(); ++Instance) {
                if (!Visible(*Instance)) {
                    continue;
                }

                const float ViewDepth{GetViewDepth(ViewProjection, Instance->mBounds)};

                for (const Renderer::FMeshDrawCommand& Section : Sections) {
                    Commands.push_back(Section);
                    Commands.back().mParticleInstance = &*Instance;
                    Commands.back().mViewDepth = ViewDepth;
                }

                ++Primitives;
            }
        }
    }

}
