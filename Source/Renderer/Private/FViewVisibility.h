/**
 * @file FViewVisibility.h
 * @brief 카메라 뷰 하나의 절두체·가림 판정을 한 번만 계산해 그림자 준비와 불투명·반투명 패스가 함께 쓰게 합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/Math/FMatrix.h"
#include "Core/Math/FVector4.h"
#include "Core/Types.h"

#include <span>

struct FBox;

namespace Renderer {

    class FScene;
    class FHzbOcclusionView;

    /**
     * @brief 뷰·투영 행렬에서 뽑은 여섯 클립 평면입니다.
     * @details 경계 상자의 8개 꼭짓점을 모두 클립 공간으로 옮기는 대신 평면마다 중심과 반지름(크기의 평면 법선 방향 투영)으로 한 번에 판정합니다.
     *          꼭짓점 8개가 모두 한 평면 밖인지와 정확히 같은 질문이며, 언리얼 FConvexVolume::IntersectBox도 같은 방식입니다.
     */
    class FViewFrustum {
    public:
        /**
         * @brief 행 벡터 규약(점 × 행렬)의 뷰·투영에서 평면을 뽑습니다.
         * @param[in] ViewProjection 월드에서 클립 공간으로 옮기는 행렬입니다.
         */
        explicit FViewFrustum(const FMatrix& ViewProjection);

        /**
         * @brief 경계 상자가 절두체와 겹칠 수 있는지 검사합니다.
         * @param[in] Bounds 월드 공간 경계 상자입니다.
         * @return 어느 한 평면 밖에 상자 전체가 있으면 false입니다.
         */
        bool Intersects(const FBox& Bounds) const;

    private:
        Core::TStaticArray<FVector4, 6> mPlanes{}; ///< xyz는 법선, w는 거리이며, 점과의 내적이 음수면 그 평면 밖입니다.
    };

    /**
     * @brief 카메라 뷰 하나에서 절두체 안에 있는 프리미티브와 그중 가려지지 않아 그릴 프리미티브입니다.
     * @details 언리얼 FViewInfo::PrimitiveVisibilityMap(SceneRendering.h)처럼 뷰마다 한 번 판정하고 결과를 패스들이 읽습니다.
     */
    class FViewVisibility {
    public:
        /**
         * @brief 장면의 모든 프리미티브를 판정합니다.
         * @param[in] Scene 판정할 장면입니다.
         * @param[in] ViewProjection 카메라 뷰·투영입니다.
         * @param[in] Occlusion 앞 프레임 HZB이며, 없으면 가림 판정을 하지 않습니다.
         */
        void Build(const Renderer::FScene& Scene, const FMatrix& ViewProjection, const Renderer::FHzbOcclusionView* Occlusion);

        /**
         * @brief 판정 결과를 버립니다.
         */
        void Reset();

        /**
         * @brief 같은 뷰·투영으로 만든 결과인지 반환합니다. 그림자처럼 다른 시점의 패스는 이 결과를 쓰지 않습니다.
         */
        bool Matches(const FMatrix& ViewProjection) const;

        /**
         * @brief 장면 배열 위치의 프리미티브 경계가 절두체와 겹치는지 반환합니다. 가림 여부와 무관합니다.
         */
        bool IsInFrustum(Index_t PrimitiveIndex) const;

        /**
         * @brief 메시 패스가 그릴 후보의 장면 배열 위치이며 오름차순입니다.
         * @details 절두체 안에 있고 가려지지 않은 메시와, 인스턴스마다 따로 판정하는 파티클 프리미티브입니다.
         */
        std::span<const Index_t> GetDrawnPrimitives() const;

        /**
         * @brief 절두체와 겹치는 프리미티브의 장면 배열 위치이며 오름차순입니다.
         * @details 가림 여부와 상관없이 담으므로, 그림자 수신자처럼 절두체만 보는 판정이 장면 전체 대신 이 목록을 돕니다.
         */
        std::span<const Index_t> GetInFrustumPrimitives() const;

    private:
        FMatrix mViewProjection{}; ///< 판정에 쓴 뷰·투영입니다.

        Core::TArray<Uint8> mInFrustum{}; ///< 장면 배열 위치마다 절두체와 겹치면 1입니다.

        Core::TArray<Index_t> mDrawnPrimitives{}; ///< 그릴 후보의 장면 배열 위치입니다.

        Core::TArray<Index_t> mInFrustumPrimitives{}; ///< 절두체와 겹치는 프리미티브의 장면 배열 위치입니다.

        bool mValid{}; ///< 결과를 쓸 수 있으면 true입니다.
    };

}
