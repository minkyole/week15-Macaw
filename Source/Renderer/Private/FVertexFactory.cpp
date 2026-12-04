#include "FVertexFactory.h"
#include "FScenePrimitive.h"
#include "Asset/USkeletalMesh.h"
#include "Asset/UTexture2D.h"
#include "Engine/FSkeletalMeshSceneProxy.h"
#include "Engine/Landscape/FLandscapeComponentSceneProxy.h"

#include <d3d11.h>

using namespace Renderer;

/** @brief 정적 메시, 스켈레탈 메시와 높이맵 지형의 전용 정점 팩토리입니다. */
namespace {
    /** @brief 정적 메시의 표면과 깊이 패스에 인스턴스 입력을 사용합니다. */
    class FStaticMeshVertexFactory final : public Renderer::FVertexFactory {
    public:
        /** @brief 정적 메시 인스턴스용 표면·깊이 셰이더를 지정합니다. */
        FStaticMeshVertexFactory();
    };

    /** @brief 본 팔레트와 선택적인 천 시뮬레이션 버퍼를 개별 메시 그리기에 연결합니다. */
    class FSkeletalMeshVertexFactory final : public Renderer::FVertexFactory {
    public:
        /** @brief 본 변형을 사용하는 표면과 깊이 패스를 지정합니다. */
        FSkeletalMeshVertexFactory();

    public:
        bool BindResources(ID3D11DeviceContext* Context, const Renderer::FScenePrimitive& Primitive, Index_t ClothAssetIndex) const override;
        void UnbindResources(ID3D11DeviceContext* Context) const override;
    };

    /** @brief GPU 스킨 캐시가 변형한 위치·법선 버퍼를 메시의 0~1번 입력 슬롯 대신 연결합니다. */
    class FSkinCachedVertexFactory final : public Renderer::FVertexFactory {
    public:
        /** @brief 정적 메시와 같은 변환만 하는 비인스턴스 표면·깊이 셰이더를 지정합니다. */
        FSkinCachedVertexFactory();

    public:
        bool BindResources(ID3D11DeviceContext* Context, const Renderer::FScenePrimitive& Primitive, Index_t ClothAssetIndex) const override;
        void UnbindResources(ID3D11DeviceContext* Context) const override;
        bool ReplacesMeshStreams() const override;
    };

    /** @brief 정점 단계에서 타일의 높이와 법선을 복원하는 높이맵 경로입니다. */
    class FLandscapeVertexFactory final : public Renderer::FVertexFactory {
    public:
        /** @brief 지형 전용 표면·깊이 셰이더와 개별 그리기 경로를 지정합니다. */
        FLandscapeVertexFactory();

    public:
        bool CreateResources(ID3D11Device* Device, const Engine::FPrimitiveSceneProxy& Proxy) const override;
        bool BindResources(ID3D11DeviceContext* Context, const Renderer::FScenePrimitive& Primitive, Index_t ClothAssetIndex) const override;
        void UnbindResources(ID3D11DeviceContext* Context) const override;

    private:
        static constexpr UINT mHeightmapSlot{13}; ///< 정점 셰이더의 높이맵 SRV 슬롯입니다.
        static constexpr UINT mHeightmapConstantsSlot{6}; ///< 타일 높이 범위와 홀 마스크 상수 버퍼 슬롯입니다.
        static constexpr UINT mHoleMaskSlot{20}; ///< 픽셀 셰이더의 원본 홀 마스크 SRV 슬롯입니다.
    };

    FStaticMeshVertexFactory::FStaticMeshVertexFactory()
        : FVertexFactory{"StaticMesh.vs.hlsl", "Depth.hlsl", true, false} {
    }

    FSkeletalMeshVertexFactory::FSkeletalMeshVertexFactory()
        : FVertexFactory{"SkinnedMesh.vs.hlsl", "Depth.hlsl", false, true} {
    }

    bool FSkeletalMeshVertexFactory::BindResources(ID3D11DeviceContext* Context, const FScenePrimitive& Primitive, Index_t ClothAssetIndex) const {
        const auto* Skinned{Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(*Primitive.mProxy)};
        const Asset::USkeletalMesh* SkeletalMesh{Skinned != nullptr ? Skinned->GetSkeletalMesh() : nullptr};
        if (SkeletalMesh == nullptr) {
            return false;
        }

        // 같은 형상을 공유해도 객체마다 본 팔레트를 다시 바인딩합니다.
        // 가중치 정점 버퍼는 5번 입력 슬롯, 본 팔레트는 정점 셰이더의 t10(Skinning.hlsl의 SkinBones)에 연결합니다.
        SkeletalMesh->BindSkinWeights(Context, 5);
        Primitive.mSkinBuffer.Bind(Context, RenderCore::EShaderStage::Vertex, 10);

        // 천 섹션은 정점별 입자 삼각형 정보(t11), 입자 위치와 법선(t12), 천 상수(b5)를 Cloth.hlsl에 연결합니다.
        if (ClothAssetIndex != InvalidIndex) {
            const auto Resources{Primitive.mClothResources.find(ClothAssetIndex)};
            if (Resources != Primitive.mClothResources.end()) {
                SkeletalMesh->BindClothVertices(Context, 11);
                Resources->second.mParticles.Bind(Context, RenderCore::EShaderStage::Vertex, 12);
                Resources->second.mConstants.Bind(Context, RenderCore::EShaderStage::Vertex, 5);
            }
        }

        return true;
    }

    void FSkeletalMeshVertexFactory::UnbindResources(ID3D11DeviceContext* Context) const {
        Asset::USkeletalMesh::UnbindSkinWeights(Context, 5);
        FScenePrimitive::FSkinBuffer::Unbind(Context, RenderCore::EShaderStage::Vertex, 10);
        Asset::USkeletalMesh::UnbindClothVertices(Context, 11);
        FScenePrimitive::FClothParticleBuffer::Unbind(Context, RenderCore::EShaderStage::Vertex, 12);
        RenderCore::TConstantBuffer<Renderer::FClothConstants>::Unbind(Context, RenderCore::EShaderStage::Vertex, 5);
    }

    // 출력 버퍼가 프리미티브마다 달라 인스턴싱하지 않고 객체 상수 버퍼로 그립니다.
    FSkinCachedVertexFactory::FSkinCachedVertexFactory()
        : FVertexFactory{"SkinCachedMesh.vs.hlsl", "Depth.hlsl", false, false} {
    }

    bool FSkinCachedVertexFactory::BindResources(ID3D11DeviceContext* Context, const FScenePrimitive& Primitive, Index_t) const {
        const FScenePrimitive::FSkinCacheEntry& Cache{Primitive.mSkinCache};
        if (!Cache.mValid) {
            return false;
        }

        // 드로 루프가 메시 버퍼를 먼저 연결하므로 UV·색상(2~3번)과 인덱스는 그대로 두고 위치·법선만 바꿉니다.
        Cache.mPositions.Bind(Context, 0);
        Cache.mTangents.Bind(Context, 1);

        return true;
    }

    void FSkinCachedVertexFactory::UnbindResources(ID3D11DeviceContext* Context) const {
        // 다음 프레임 디스패치가 같은 버퍼를 UAV로 연결하기 전에 입력 조립 연결을 풉니다.
        RenderCore::TVertexBuffer<Core::TStaticArray<float, 3>>::Unbind(Context, 0);
        RenderCore::TVertexBuffer<Core::TStaticArray<float, 7>>::Unbind(Context, 1);
    }

    bool FSkinCachedVertexFactory::ReplacesMeshStreams() const {
        return true;
    }

    // 높이맵을 타일별로 바인딩할 수 있도록 Landscape는 개별 드로를 사용합니다.
    FLandscapeVertexFactory::FLandscapeVertexFactory()
        : FVertexFactory{"Landscape.vs.hlsl", "LandscapeDepth.vs.hlsl", false, false} {
    }

    bool FLandscapeVertexFactory::CreateResources(ID3D11Device* Device, const Engine::FPrimitiveSceneProxy& Proxy) const {
        const auto& Landscape{static_cast<const Engine::FLandscapeComponentSceneProxy&>(Proxy)};
        if (!Landscape.GetHeightmap()->CreateResources(Device)) {
            return false;
        }

        // Weightmap 준비 실패 시에도 타일은 기본 표면 경로로 그릴 수 있습니다.
        if (const auto& Weightmap{Landscape.GetWeightmapData().mTexture}; Weightmap != nullptr) {
            Weightmap->CreateResources(Device);
        }

        return true;
    }

    bool FLandscapeVertexFactory::BindResources(ID3D11DeviceContext* Context, const FScenePrimitive& Primitive, Index_t) const {
        ID3D11ShaderResourceView* View{static_cast<const Engine::FLandscapeComponentSceneProxy&>(*Primitive.mProxy).GetHeightmap()->GetShaderResourceView()};

        if (View == nullptr || !Primitive.mLandscapeHeightmapConstants.IsCreated()) {
            return false;
        }

        Primitive.mLandscapeHeightmapConstants.Bind(Context, RenderCore::EShaderStage::Vertex, mHeightmapConstantsSlot);
        Context->VSSetShaderResources(mHeightmapSlot, 1, &View);

        ID3D11ShaderResourceView* Mask{Primitive.mLandscapeHoleMask.Get()};
        Context->PSSetShaderResources(mHoleMaskSlot, 1, &Mask);

        if (Mask != nullptr) {
            Primitive.mLandscapeHeightmapConstants.Bind(Context, RenderCore::EShaderStage::Pixel, mHeightmapConstantsSlot);
        }

        return true;
    }

    void FLandscapeVertexFactory::UnbindResources(ID3D11DeviceContext* Context) const {
        ID3D11ShaderResourceView* Empty{};
        Context->VSSetShaderResources(mHeightmapSlot, 1, &Empty);
        Context->PSSetShaderResources(mHoleMaskSlot, 1, &Empty);
        RenderCore::TConstantBuffer<Renderer::FLandscapeHeightmapConstants>::Unbind(Context, RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, mHeightmapConstantsSlot);
    }
}

FVertexFactory::FVertexFactory(const char* SurfaceShader, const char* DepthShader, bool Instanced, bool Skinned)
    : mSurfaceShader{SurfaceShader},
      mDepthShader{DepthShader},
      mInstanced{Instanced},
      mSkinned{Skinned} {
}

FVertexFactory::~FVertexFactory() = default;

const FVertexFactory& FVertexFactory::Get(Engine::EVertexFactoryType Type) {
    static const FStaticMeshVertexFactory Static{};
    static const FSkeletalMeshVertexFactory Skinned{};
    static const FVertexFactory Particle{"ParticleMesh.vs.hlsl", "Depth.hlsl", true, false};
    static const FLandscapeVertexFactory Landscape{};
    static const FSkinCachedVertexFactory SkinCached{};

    switch (Type) {
    case Engine::EVertexFactoryType::Skinned:
        return Skinned;
    case Engine::EVertexFactoryType::Particle:
        return Particle;
    case Engine::EVertexFactoryType::Landscape:
        return Landscape;
    case Engine::EVertexFactoryType::SkinCached:
        return SkinCached;
    default:
        return Static;
    }
}

const char* FVertexFactory::GetSurfaceShader() const {
    return mSurfaceShader;
}

const char* FVertexFactory::GetDepthShader() const {
    return mDepthShader;
}

bool FVertexFactory::IsInstanced() const {
    return mInstanced;
}

bool FVertexFactory::IsSkinned() const {
    return mSkinned;
}

bool FVertexFactory::CreateResources(ID3D11Device*, const Engine::FPrimitiveSceneProxy&) const {
    return true;
}

bool FVertexFactory::BindResources(ID3D11DeviceContext*, const FScenePrimitive&, Index_t) const {
    return true;
}

void FVertexFactory::UnbindResources(ID3D11DeviceContext*) const {
}

bool FVertexFactory::ReplacesMeshStreams() const {
    return false;
}
