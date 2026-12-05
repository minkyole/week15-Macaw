/**
 * @file FViewVisibility.cpp
 * @brief 카메라 뷰 가시성 판정 구현입니다.
 * @ingroup Renderer
 */

#include "FViewVisibility.h"

#include "Core/Math/FBox.h"
#include "Core/Stats.h"
#include "FScenePrimitive.h"
#include "FHzbOcclusion.h"
#include "FScene.h"
#include "Engine/Particles/FParticleRenderData.h"

#include <cmath>
#include <cstring>

namespace Renderer {

    Renderer::FViewFrustum::FViewFrustum(const FMatrix& ViewProjection) {
        // 클립 좌표 성분 c = 점 · 열 c이므로, 예를 들어 x ≥ -w는 점 · (열 3 + 열 0) ≥ 0입니다.
        const auto Column{[&ViewProjection](Index_t Index) {
            return FVector4{ViewProjection(0, Index), ViewProjection(1, Index), ViewProjection(2, Index), ViewProjection(3, Index)};
        }};
        const FVector4 X{Column(0)};
        const FVector4 Y{Column(1)};
        const FVector4 Z{Column(2)};
        const FVector4 W{Column(3)};

        mPlanes = {
            FVector4{W.x + X.x, W.y + X.y, W.z + X.z, W.w + X.w},
            FVector4{W.x - X.x, W.y - X.y, W.z - X.z, W.w - X.w},
            FVector4{W.x + Y.x, W.y + Y.y, W.z + Y.z, W.w + Y.w},
            FVector4{W.x - Y.x, W.y - Y.y, W.z - Y.z, W.w - Y.w},
            Z,
            FVector4{W.x - Z.x, W.y - Z.y, W.z - Z.z, W.w - Z.w},
        };
    }

    bool Renderer::FViewFrustum::Intersects(const FBox& Bounds) const {
        const float CenterX{(Bounds.mMinimum.x + Bounds.mMaximum.x) * 0.5f};
        const float CenterY{(Bounds.mMinimum.y + Bounds.mMaximum.y) * 0.5f};
        const float CenterZ{(Bounds.mMinimum.z + Bounds.mMaximum.z) * 0.5f};
        // 최솟값과 최댓값이 뒤바뀐 상자도 꼭짓점 집합은 같으므로 절댓값을 씁니다.
        const float ExtentX{std::abs(Bounds.mMaximum.x - Bounds.mMinimum.x) * 0.5f};
        const float ExtentY{std::abs(Bounds.mMaximum.y - Bounds.mMinimum.y) * 0.5f};
        const float ExtentZ{std::abs(Bounds.mMaximum.z - Bounds.mMinimum.z) * 0.5f};

        for (const FVector4& Plane : mPlanes) {
            // 상자에서 평면 안쪽으로 가장 멀리 나간 꼭짓점의 거리이며, 이것도 음수면 꼭짓점 8개가 모두 밖입니다.
            const float Distance{CenterX * Plane.x + CenterY * Plane.y + CenterZ * Plane.z + Plane.w};
            const float Radius{ExtentX * std::abs(Plane.x) + ExtentY * std::abs(Plane.y) + ExtentZ * std::abs(Plane.z)};

            if (Distance + Radius < 0.0f) {
                return false;
            }
        }

        return true;
    }

    void Renderer::FViewVisibility::Build(const Renderer::FScene& Scene, const FMatrix& ViewProjection, const Renderer::FHzbOcclusionView* Occlusion) {
        static Core::FStat BuildTime{"render", "View visibility CPU", Core::EStatUnit::Milliseconds};
        static Core::FStat OccludedPrimitives{"render", "HZB occluded primitives (sum of views)"};
        const Core::FScopedStatTimer BuildTimer{BuildTime};

        const auto& Primitives{Scene.GetPrimitives()};
        const Renderer::FViewFrustum Frustum{ViewProjection};

        mViewProjection = ViewProjection;
        mInFrustum.assign(Primitives.size(), 0);
        mDrawnPrimitives.clear();
        mInFrustumPrimitives.clear();
        mValid = true;

        Uint32 Occluded{};

        for (Index_t Index{}; Index < Primitives.size(); ++Index) {
            const Engine::FPrimitiveSceneProxy& Proxy{*Primitives[Index].mProxy};
            const bool InFrustum{Frustum.Intersects(Proxy.mBounds)};
            mInFrustum[Index] = InFrustum;

            if (InFrustum) {
                mInFrustumPrimitives.push_back(Index);
            }

            // 파티클은 인스턴스마다 경계가 따로 있어 패스가 직접 판정하고, 글자·스프라이트는 메시 패스가 그리지 않습니다.
            if (Proxy.mParticles != nullptr) {
                mDrawnPrimitives.push_back(Index);

                continue;
            }

            if (!InFrustum || Proxy.mText.has_value() || Proxy.mSprite.has_value()) {
                continue;
            }

            if (Occlusion != nullptr && Occlusion->IsOccluded(Proxy.mBounds)) {
                ++Occluded;

                continue;
            }

            mDrawnPrimitives.push_back(Index);
        }

        OccludedPrimitives.Add(Occluded);
    }

    void Renderer::FViewVisibility::Reset() {
        mValid = false;
    }

    bool Renderer::FViewVisibility::Matches(const FMatrix& ViewProjection) const {
        return mValid && std::memcmp(&mViewProjection, &ViewProjection, sizeof(FMatrix)) == 0;
    }

    bool Renderer::FViewVisibility::IsInFrustum(Index_t PrimitiveIndex) const {
        return PrimitiveIndex < mInFrustum.size() && mInFrustum[PrimitiveIndex] != 0;
    }

    std::span<const Index_t> Renderer::FViewVisibility::GetDrawnPrimitives() const {
        return mDrawnPrimitives;
    }

    std::span<const Index_t> Renderer::FViewVisibility::GetInFrustumPrimitives() const {
        return mInFrustumPrimitives;
    }

}
