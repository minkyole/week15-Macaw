/**
 * @file FMeshPassParameters.h
 * @brief 메시 패스를 한 번 그릴 때마다 달라지는 출력 타깃과 뷰 투영을 정의합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/Math/FMatrix.h"
#include "Core/Math/FVector4.h"
#include "Core/Types.h"
#include "FPassTarget.h"

#include <span>

namespace Renderer {

    struct FLandscapeViewLods;
    struct FMeshDrawCommand;
    class FDXRenderTarget;

    struct FDirectionalShadowCull {
    public:
        bool Intersects(const FBox& Bounds, bool CastFarShadow) const;

    public:
        Core::TStaticArray<FVector4, 19> mPlanes{};
        Index_t mPlaneCount{};
        FVector mOrigin{};
        float mMinimumScreenRadiusSquared{};
        bool mFarCascade{};
    };

    /**
     * @brief 그림자 깊이를 그릴 때 정적 캐스터와 움직이는 캐스터 중 어느 쪽을 그릴지 고릅니다.
     * @details 정적 캐스터만 그린 깊이를 캐시해 두고, 움직이는 캐스터는 매 프레임 그 위에 그리는 데 씁니다.
     */
    enum class EShadowCasterMobility : Uint8 {
        All,     ///< 모든 캐스터입니다.
        Static,  ///< FScene::IsMovableCaster가 false인 캐스터만입니다.
        Movable, ///< FScene::IsMovableCaster가 true인 캐스터만입니다.
    };

    /**
     * @brief 메시 패스를 한 번 그릴 때마다 달라지는 출력 타깃과 뷰 투영 묶음입니다.
     */
    struct FMeshPassParameters {
    public:

        /**
         * @brief 패스 결과를 기록할 출력 타깃입니다.
         */
        Renderer::FPassTarget mTarget{};

        /**
         * @brief 호출자가 소유하는 출력 컬러 렌더 타깃 뷰 목록입니다.
         */
        std::span<ID3D11RenderTargetView* const> mColorAttachments{};

        /**
         * @brief 정점 변환과 프러스텀 컬링에 함께 사용하는 월드→클립 행렬입니다.
         */
        FMatrix mViewProjection{};

        /**
         * @brief 패스에 사용하는 래스터라이저 상태입니다.
         */
        ID3D11RasterizerState* mRasterizer{};

        const FDirectionalShadowCull* mDirectionalShadowCull{};

        /**
         * @brief 그릴 캐스터 종류이며, 그림자 깊이 패스에서만 의미가 있습니다.
         */
        EShadowCasterMobility mCasterMobility{EShadowCasterMobility::All};

        /**
         * @brief nullptr가 아니면 장면 전체 대신 이 장면 배열 위치(오름차순)만 그립니다. 점·스포트 광원 그림자 타일이 광원 구와 겹치는 캐스터만 넘깁니다.
         */
        const Core::TArray<Index_t>* mCasterCandidates{};
        bool mCasterCandidatesCulled{};

        // BeginRenderingViewFamily()가 소유하는 테이블을 패스들이 공유합니다.
        const FLandscapeViewLods* mLandscapeLods{};

        // 디버그 표시가 켜진 뷰의 불투명 지형 드로를 수집합니다.
        Core::TArray<FMeshDrawCommand>* mLandscapeDebugCommands{};
        Renderer::FDXRenderTarget* mOcclusionTarget{};
    };

}
