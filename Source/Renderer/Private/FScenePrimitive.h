/**
 * @file FScenePrimitive.h
 * @brief 렌더 장면의 프리미티브 프록시와 GPU 객체 상수 버퍼입니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/FRevision.h"
#include "Engine/FPrimitiveSceneProxy.h"
#include "FClothConstants.h"
#include "FObjectConstants.h"
#include "RenderCore/TConstantBuffer.h"
#include "RenderCore/TShaderVertexBuffer.h"
#include "RenderCore/TStructuredBuffer.h"
#include "Core/Types.h"

#include <d3d11.h>
#include <wrl/client.h>

namespace Asset {
    class UStaticMesh;
}

namespace Renderer {

    /** @brief 정점 셰이더가 타일 격자를 높이맵 텍셀에 대응시키고 높이를 복원하는 상수입니다. */
    struct FLandscapeHeightmapConstants {
        FVector4 mOriginAndQuadsPerMeter{}; ///< XY는 페이지 안의 시작 텍셀이며 Z는 미터당 쿼드 수입니다.
        FVector4 mHeightRangeAndHoleMask{}; ///< XY는 높이 범위, Z는 홀 마스크의 한 변 길이, W는 HeightField 대각선 플래그입니다.
    };

    /**
     * @brief 렌더 장면의 프리미티브 프록시와 GPU 객체 상수 버퍼입니다.
     * @ingroup Renderer
     */
    struct FScenePrimitive {
    public:
        /**
         * @brief 한 원소가 스키닝 행렬과 법선용 역전치 행렬인 본 팔레트 버퍼입니다.
         */
        using FSkinBuffer = RenderCore::TStructuredBuffer<Core::TStaticArray<FMatrix, 2>>;

        /**
         * @brief 천 에셋 하나의 입자 위치와 법선 버퍼입니다.
         */
        using FClothParticleBuffer = RenderCore::TStructuredBuffer<Renderer::FClothParticleGpu>;

        /**
         * @brief 천 에셋 하나를 그릴 때 정점 셰이더에 넘기는 GPU 자원입니다.
         */
        struct FClothResources {
            /**
             * @brief 기준 뼈 좌표의 입자 위치와 법선입니다.
             */
            FClothParticleBuffer mParticles{};

            /**
             * @brief 입자 좌표를 컴포넌트 좌표로 바꾸는 행렬과 섞는 비율입니다.
             */
            RenderCore::TConstantBuffer<Renderer::FClothConstants> mConstants{};
        };

        /**
         * @brief 장면이 소유한 프리미티브 프록시입니다.
         */
        /**
         * @brief GPU 스킨 캐시가 프리미티브마다 보관하는 현재 포즈의 정점입니다.
         * @details 언리얼 FGPUSkinCacheEntry처럼 포즈가 바뀐 프레임에 한 번만 스키닝하고, 표면·그림자 패스는 이 버퍼를 정적 정점처럼 읽습니다.
         */
        struct FSkinCacheEntry {
            RenderCore::TRWVertexBuffer<Core::TStaticArray<float, 3>> mPositions{}; ///< 입력 슬롯 0에 연결하는 위치입니다.

            RenderCore::TRWVertexBuffer<Core::TStaticArray<float, 7>> mTangents{}; ///< 입력 슬롯 1에 연결하는 법선과 접선입니다.

            const Asset::UStaticMesh* mMesh{}; ///< 출력 버퍼를 만든 형상이며 바뀌면 다시 스키닝합니다.

            Uint32 mVertexCount{}; ///< 출력한 GPU 정점 수이며 형상의 정점 합치기 결과가 바뀌면 다시 스키닝합니다.

            Core::FRevision mPoseRevision{}; ///< 마지막으로 스키닝한 본 팔레트의 포즈 리비전입니다.

            bool mValid{}; ///< 현재 프레임 패스가 이 출력을 읽어도 되는지 여부입니다.
        };

        struct FStaticDrawSection {
            CoreUObject::TObjectRef<Asset::UMaterial> mMaterial{};
            Uint32 mFirstIndex{};
            Uint32 mIndexCount{};
        };

        struct FStaticDrawCache {
            Core::TArray<FStaticDrawSection> mSections{};
            Core::FRevision mLayoutRevision{};
            Index_t mLod{InvalidIndex};
        };

        /**
         * @brief 패스가 사용할 정점 팩토리이며 스킨 캐시 출력이 유효하면 SkinCached를 고릅니다.
         * @return 렌더러가 고른 정점 팩토리 종류입니다.
         */
        Engine::EVertexFactoryType GetVertexFactoryType() const {
            return mSkinCache.mValid ? Engine::EVertexFactoryType::SkinCached : mProxy->GetVertexFactoryType();
        }

        std::unique_ptr<Engine::FPrimitiveSceneProxy> mProxy{};

        /**
         * @brief 객체별 GPU 상수 버퍼입니다.
         */
        RenderCore::TConstantBuffer<Renderer::FObjectConstants> mObjectBuffer{};

        /**
         * @brief 프리미티브 드로에 사용하는 월드·UV·그림자 상수의 CPU 사본입니다.
         */
        Renderer::FObjectConstants mObjectConstants{};

        RenderCore::TConstantBuffer<Renderer::FLandscapeHeightmapConstants> mLandscapeHeightmapConstants{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mLandscapeHoleMask{}; ///< 원본 쿼드당 홀 삼각형 비트를 하나의 텍셀에 저장합니다.

        /**
         * @brief 객체별 스키닝 행렬과 법선용 역전치 행렬을 담아 정점 셰이더에서 읽는 구조화 버퍼입니다.
         */
        FSkinBuffer mSkinBuffer{};

        /**
         * @brief 마지막으로 GPU에 업로드한 포즈 개정입니다.
         */
        Core::FRevision mUploadedPoseRevision{};

        mutable FSkinCacheEntry mSkinCache{}; ///< 렌더러가 프레임 시작에 갱신하는 스킨 캐시 출력입니다.

        /**
         * @brief 천 에셋 번호별 입자 버퍼와 천 상수입니다.
         */
        Core::TMap<Index_t, FClothResources> mClothResources{};

        /**
         * @brief 마지막으로 GPU에 업로드한 천 결과 개정입니다.
         */
        Core::FRevision mUploadedClothRevision{};

        /**
         * @brief 그림자 깊이에 영향을 주는 이 프리미티브의 상태(추가·프록시 교체·변환)가 마지막으로 바뀐 개정입니다.
         * @details 그림자 타일은 자기 절두체 안 캐스터들의 이 값만 비교하므로, 먼 곳의 캐스터가 움직여도 무효가 되지 않습니다.
         */
        Core::FRevision mShadowRevision{Core::FRevision::Next()};

        /**
         * @brief 처음 등록된 뒤 월드 행렬이 바뀐 적이 있으면 true입니다. 언리얼의 Movable처럼 그림자 캐시에 넣지 않고 매 프레임 그립니다.
         */
        bool mMoved{};

        mutable FStaticDrawCache mStaticDrawCache{};
    };

}
