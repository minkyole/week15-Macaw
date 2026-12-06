/**
 * @file FOpaqueMeshPass.cpp
 * @brief 보이는 메시의 표면과 깊이를 G-buffer에 기록하는 메시 패스입니다.
 * @ingroup Renderer
 */

#include "FOpaqueMeshPass.h"
#include "Asset/USkeletalMesh.h"

#include "FScenePrimitive.h"
#include "Renderer/Renderer.h"
#include "Asset/UMaterial.h"
#include "Asset/UStaticMesh.h"
#include "Engine/FSceneViewFamily.h"

#include <limits>
#include <span>

namespace Renderer {

    /**
     * @brief 표면과 깊이를 기록하는 기본 패스 종류를 반환합니다.
     */
    Renderer::EMeshPass Renderer::FOpaqueMeshPass::GetType() const {
        return Renderer::EMeshPass::OpaqueMeshPass;
    }

    /**
     * @brief 머티리얼이 없거나 준비에 실패한 SubMesh가 쓸 기본 머티리얼과 파이프라인을 준비합니다.
     */
    bool Renderer::FOpaqueMeshPass::BeginCommands(const Engine::FSceneViewFamily& Family) {
        mPreparedMaterials.clear();
        mDefaultMaterial = mRenderer->GetDefaultMaterial();
        mPreparedDefaultMaterial = GetMaterialState(mDefaultMaterial);

        if (mPreparedDefaultMaterial == nullptr) {
            return false;
        }

        Renderer::FMaterialPipeline* Pipeline{mRenderer->GetMaterialPipeline(*mPreparedDefaultMaterial->mMaterial, Family.mViewMode, Engine::EVertexFactoryType::Static, Family.mShowFlags.mShadows)};
        return Pipeline != nullptr && PrepareMaterial(*mPreparedDefaultMaterial, 0.0f);
    }

    /**
     * @brief 프리미티브 표시 플래그가 켜져 있으면 모든 메시 프리미티브를 대상으로 합니다.
     */
    bool Renderer::FOpaqueMeshPass::Includes(const Renderer::FScenePrimitive&, const Engine::FSceneViewFamily& Family) const {
        return Family.mShowFlags.mPrimitives;
    }

    /**
     * @brief SubMesh마다 덮어쓰기·슬롯·기본 머티리얼 순으로 머티리얼을 정해 해당 파이프라인 드로를 추가합니다.
     */
    void Renderer::FOpaqueMeshPass::AddCommands(const Renderer::FScenePrimitive& Primitive, Asset::UStaticMesh& Mesh, const Engine::FSceneViewFamily& Family, Core::TArray<Renderer::FMeshDrawCommand>& Commands, const Engine::FParticleMeshBatch* ParticleBatch) {
        const Engine::EVertexFactoryType FactoryType{ParticleBatch != nullptr ? Engine::EVertexFactoryType::Particle : Primitive.GetVertexFactoryType()};
        const bool ReceiveShadows{Family.mShowFlags.mShadows && (ParticleBatch != nullptr || Primitive.mProxy->mReceiveShadow)};
        const bool LandscapeHoles{Primitive.mLandscapeHoleMask != nullptr};
        const float TexturePixels{GetTextureScreenSize(Family, Primitive.mProxy->mBounds)};

        // 파티클 메시는 인스턴스마다 거리가 달라 원본으로 그립니다.
        const Index_t Lod{ParticleBatch != nullptr ? 0 : SelectLod(Primitive, Mesh, Family)};

        if (FactoryType == Engine::EVertexFactoryType::Static && !LandscapeHoles && AddStaticCommands(Primitive, Mesh, Family, Commands, Lod, ReceiveShadows, TexturePixels)) {
            return;
        }

        const auto& SubMeshes{Mesh.GetMeshData().GetSubMeshes()};
        for (Index_t SubMeshIndex{}; SubMeshIndex < SubMeshes.size(); ++SubMeshIndex) {
            const Asset::FSubMesh& SubMesh{SubMeshes[SubMeshIndex]};
            Asset::UMaterial* Material{ResolveMaterial(Primitive, SubMesh.GetMaterialIndex(), mDefaultMaterial.Get(), ParticleBatch)};

            if (Material->GetBlendMode() != Asset::EBlendMode::Opaque) {
                continue;
            }

            if (FPreparedMaterial* Prepared{GetMaterialState(Material)}; Prepared == nullptr || !PrepareMaterial(*Prepared, TexturePixels)) {
                Material = mDefaultMaterial;
            }

            // 천 섹션은 정점을 입자 위치로 옮기는 천 변형 셰이더로 그립니다.
            const Index_t ClothAssetIndex{GetClothAssetIndex(Primitive, SubMeshIndex)};
            const bool Cloth{ClothAssetIndex != InvalidIndex};
            Renderer::FMaterialPipeline* Pipeline{mRenderer->GetMaterialPipeline(*Material, Family.mViewMode, FactoryType, ReceiveShadows, Cloth, LandscapeHoles)};

            if (Pipeline == nullptr) {
                // 실패한 스킨 셰이더를 정적 파이프라인으로 대신 그리면 바인드 포즈가 노출됩니다.
                Material = mDefaultMaterial;
                Pipeline = mRenderer->GetMaterialPipeline(*Material, Family.mViewMode, FactoryType, ReceiveShadows, Cloth, LandscapeHoles);
            }

            if (Pipeline != nullptr) {
                const Core::TStaticArray<Uint32, 2> Range{Mesh.GetLodSubMeshRange(ClothAssetIndex != InvalidIndex ? 0 : Lod, SubMeshIndex)};
                Commands.emplace_back(Pipeline, Material, &Mesh, &Primitive, Range[0], Range[1], ClothAssetIndex);
            }
        }
    }

    bool Renderer::FOpaqueMeshPass::AddStaticCommands(const Renderer::FScenePrimitive& Primitive, Asset::UStaticMesh& Mesh, const Engine::FSceneViewFamily& Family, Core::TArray<Renderer::FMeshDrawCommand>& Commands, Index_t Lod, bool ReceiveShadows, float TexturePixels) {
        auto& Cache{Primitive.mStaticDrawCache};
        const Core::FRevision LayoutRevision{Mesh.GetLodLayoutRevision()};
        if (Cache.mLayoutRevision != LayoutRevision || Cache.mLod != Lod) {
            const std::span<const Asset::FStaticMeshLodSection> Sections{Mesh.GetLodSections(Lod)};
            if (Sections.empty()) {
                return false;
            }

            const auto& Slots{Primitive.mProxy->mMaterials};
            Cache.mSections.clear();
            Cache.mSections.reserve(Sections.size());

            for (const Asset::FStaticMeshLodSection& Section : Sections) {
                const CoreUObject::TObjectRef<Asset::UMaterial> Material{Section.mMaterialIndex < Slots.size() ? Slots[Section.mMaterialIndex] : CoreUObject::TObjectRef<Asset::UMaterial>{}};
                Cache.mSections.push_back({Material, Section.mFirstIndex, Section.mIndexCount});
            }

            Cache.mLayoutRevision = LayoutRevision;
            Cache.mLod = Lod;
        }

        FPreparedMaterial* Override{GetMaterialState(Primitive.mProxy->mMaterial)};
        for (const Renderer::FScenePrimitive::FStaticDrawSection& Section : Cache.mSections) {
            FPreparedMaterial* Prepared{Override != nullptr ? Override : GetMaterialState(Section.mMaterial)};
            if (Prepared == nullptr) {
                Prepared = mPreparedDefaultMaterial;
            }

            if (!Prepared->mOpaque) {
                continue;
            }

            Asset::UMaterial* Material{Prepared->mMaterial};
            Renderer::FMaterialPipeline* Pipeline{};
            if (PrepareMaterial(*Prepared, TexturePixels)) {
                Renderer::FMaterialPipeline*& CachedPipeline{Prepared->mStaticPipelines[static_cast<Index_t>(ReceiveShadows)]};
                if (CachedPipeline == nullptr) {
                    CachedPipeline = mRenderer->GetMaterialPipeline(*Material, Family.mViewMode, Engine::EVertexFactoryType::Static, ReceiveShadows);
                }
                Pipeline = CachedPipeline;
            }

            if (Pipeline == nullptr) {
                Material = mPreparedDefaultMaterial->mMaterial;
                Pipeline = mRenderer->GetMaterialPipeline(*Material, Family.mViewMode, Engine::EVertexFactoryType::Static, ReceiveShadows);
            }

            if (Pipeline != nullptr) {
                Commands.emplace_back(Pipeline, Material, &Mesh, &Primitive, Section.mFirstIndex, Section.mIndexCount);
            }
        }

        return true;
    }

    Renderer::FOpaqueMeshPass::FPreparedMaterial* Renderer::FOpaqueMeshPass::GetMaterialState(const CoreUObject::TObjectRef<Asset::UMaterial>& Material) {
        const CoreUObject::FObjectHandle Handle{Material.GetHandle()};
        if (!Handle.IsValid()) {
            return nullptr;
        }

        const auto [Position, Inserted]{mPreparedMaterials.try_emplace(Handle)};
        FPreparedMaterial& Prepared{Position->second};
        if (Inserted) {
            Prepared.mMaterial = Material.Get();
            Prepared.mOpaque = Prepared.mMaterial != nullptr && Prepared.mMaterial->GetBlendMode() == Asset::EBlendMode::Opaque;
        }

        return Prepared.mMaterial != nullptr ? &Prepared : nullptr;
    }

    bool Renderer::FOpaqueMeshPass::PrepareMaterial(FPreparedMaterial& Prepared, float TexturePixels) {
        const float Demand{TexturePixels > 0.0f ? TexturePixels : std::numeric_limits<float>::infinity()};
        if (Prepared.mPixels >= Demand) {
            return true;
        }

        Prepared.mStaticPipelines = {};
        if (!Prepared.mMaterial->CreateResources(mDevice, mContext, TexturePixels)) {
            Prepared.mPixels = {};
            return false;
        }

        Prepared.mPixels = Demand;
        return true;
    }

}
