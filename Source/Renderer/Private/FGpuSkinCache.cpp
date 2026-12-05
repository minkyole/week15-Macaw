/**
 * @file FGpuSkinCache.cpp
 * @brief 포즈가 바뀐 스켈레탈 메시를 컴퓨트 셰이더로 한 번만 스키닝해 모든 패스가 공유하게 합니다.
 * @ingroup Renderer
 */

#include "FGpuSkinCache.h"
#include "FScene.h"
#include "Asset/USkeletalMesh.h"
#include "Asset/UStaticMesh.h"
#include "Engine/FSkeletalMeshSceneProxy.h"

namespace Renderer {

    namespace {
        /**
         * @brief GpuSkinCache.hlsl의 numthreads와 같은 스레드 그룹 크기입니다.
         */
        constexpr Uint32 SkinCacheThreadGroupSize{64};
    }

    /**
     * @brief 스키닝 컴퓨트 셰이더를 생성합니다.
     */
    bool FGpuSkinCache::CreateShaders(ID3D11Device* Device, std::span<const Uint8> ComputeCode) {
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> Shader{};

        if (FAILED(Device->CreateComputeShader(ComputeCode.data(), ComputeCode.size(), nullptr, Shader.GetAddressOf()))) {
            return false;
        }

        mShader = std::move(Shader);

        return true;
    }

    /**
     * @brief 장면의 스킨 프리미티브 중 포즈가 바뀐 것만 다시 스키닝하고 캐시 사용 여부를 갱신합니다.
     */
    Uint32 FGpuSkinCache::Update(ID3D11Device* Device, ID3D11DeviceContext* Context, const Renderer::FScene& Scene, bool Enabled) {
        Core::FString Error{};
        Enabled = Enabled && mShader != nullptr && mConstants.Create(Device, Error);
        Uint32 SkinnedVertices{};
        bool Bound{};

        // 스킨 캐시 출력은 스키닝 프록시에만 생기므로(FScene::AddPrimitive가 교체 때 나머지를 무효화) 스키닝 목록만 봅니다.
        // 캐시를 끈 프레임에도 이 목록의 출력은 무효로 돌려야 표면 패스가 예전 스키닝 결과를 읽지 않습니다.
        const auto& Primitives{Scene.GetPrimitives()};

        for (const Index_t PrimitiveIndex : Scene.GetSkinnedPrimitives()) {
            const Renderer::FScenePrimitive& Primitive{Primitives[PrimitiveIndex]};
            Renderer::FScenePrimitive::FSkinCacheEntry& Cache{Primitive.mSkinCache};
            const auto* Skinned{Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(*Primitive.mProxy)};
            Asset::USkeletalMesh* SkeletalMesh{Skinned != nullptr ? Skinned->GetSkeletalMesh() : nullptr};
            Asset::UStaticMesh* Mesh{Primitive.mProxy->mMesh.Get()};

            // 천 섹션은 정점 셰이더에서 스키닝 결과와 입자 위치를 섞으므로 기존 경로로 그립니다.
            if (!Enabled || SkeletalMesh == nullptr || Mesh == nullptr || !Primitive.mClothResources.empty() || !Primitive.mSkinBuffer.IsCreated()) {
                Cache.mValid = false;

                continue;
            }

            if (!SkeletalMesh->CreateResources(Device) || (!Mesh->HasResources() && !Mesh->CreateResources(Device))) {
                Cache.mValid = false;

                continue;
            }

            // 형상은 같은 정점을 합친 GPU 정점 수로 버퍼를 만들고, 가중치 버퍼도 같은 순서로 모읍니다.
            const Uint32 VertexCount{Mesh->GetGpuVertexCount()};

            if (Cache.mValid && Cache.mMesh == Mesh && Cache.mVertexCount == VertexCount && Cache.mPoseRevision == Primitive.mUploadedPoseRevision) {
                continue;
            }

            Cache.mValid = false;

            ID3D11ShaderResourceView* Inputs[]{Mesh->GetPositionShaderResourceView(), Mesh->GetTangentShaderResourceView(), SkeletalMesh->GetSkinWeightShaderResourceView()};

            if (VertexCount == 0 || Inputs[0] == nullptr || Inputs[1] == nullptr || Inputs[2] == nullptr) {
                continue;
            }

            if (!Cache.mPositions.Reserve(Device, VertexCount, Error) || !Cache.mTangents.Reserve(Device, VertexCount, Error)) {
                continue;
            }

            if (!Bound) {
                // 이전 프레임이 출력 버퍼를 입력 슬롯에 남겼다면 UAV 연결 전에 풉니다.
                ID3D11Buffer* EmptyBuffers[2]{};
                const UINT Zeros[2]{};
                Context->IASetVertexBuffers(0, 2, EmptyBuffers, Zeros, Zeros);
                Context->CSSetShader(mShader.Get(), nullptr, 0);
                mConstants.Bind(Context, RenderCore::EShaderStage::Compute, 0);
                Bound = true;
            }

            mConstants.Update(Context, {VertexCount, {}});
            Context->CSSetShaderResources(0, 3, Inputs);
            Primitive.mSkinBuffer.Bind(Context, RenderCore::EShaderStage::Compute, 10);

            ID3D11UnorderedAccessView* Outputs[]{Cache.mPositions.GetUnorderedAccessView(), Cache.mTangents.GetUnorderedAccessView()};
            Context->CSSetUnorderedAccessViews(0, 2, Outputs, nullptr);
            Context->Dispatch((VertexCount + SkinCacheThreadGroupSize - 1) / SkinCacheThreadGroupSize, 1, 1);

            Cache.mMesh = Mesh;
            Cache.mVertexCount = VertexCount;
            Cache.mPoseRevision = Primitive.mUploadedPoseRevision;
            Cache.mValid = true;
            SkinnedVertices += VertexCount;
        }

        if (Bound) {
            // 출력 버퍼를 정점 버퍼로 읽기 전에 UAV 연결을 모두 풉니다.
            ID3D11UnorderedAccessView* EmptyOutputs[2]{};
            ID3D11ShaderResourceView* EmptyInputs[3]{};
            Context->CSSetUnorderedAccessViews(0, 2, EmptyOutputs, nullptr);
            Context->CSSetShaderResources(0, 3, EmptyInputs);
            Renderer::FScenePrimitive::FSkinBuffer::Unbind(Context, RenderCore::EShaderStage::Compute, 10);
            mConstants.Unbind(Context, RenderCore::EShaderStage::Compute, 0);
            Context->CSSetShader(nullptr, nullptr, 0);
        }

        return SkinnedVertices;
    }

}
