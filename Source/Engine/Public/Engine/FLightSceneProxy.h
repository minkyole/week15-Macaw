/**
 * @file FLightSceneProxy.h
 * @brief 렌더 장면에 복사하는 광원 상태와 에디터 아이콘의 비소유 참조입니다.
 * @ingroup Engine
 */

#pragma once

#include "CoreUObject/TObjectRef.h"
#include "Core/Literals/AngleFunctions.h"

#include "Core/Guid.h"
#include "Core/ReflectionMacros.h"
#include "Core/Math/FVector.h"
#include "Core/Math/FVector4.h"
#include "Engine/ELightType.h"
#include "Engine/EComponentMobility.h"
#include "Engine/EShadowBiasPreset.h"

namespace Asset {
    class UTexture2D;
}

namespace Engine {

    struct FPrimitiveSceneProxy;

    /**
     * @brief 렌더 장면에 복사하는 광원 상태와 에디터 아이콘의 비소유 참조입니다.
     * @ingroup Engine
     */
    struct FLightSceneProxy {
    public:

        /**
         * @brief 광원 아이콘을 에디터 빌보드 프리미티브로 구성합니다.
         * @return 광원 GUID와 위치·아이콘을 가진 프리미티브 프록시입니다.
         */
        Engine::FPrimitiveSceneProxy CreateIconProxy() const;

        /**
         * @brief 원본 광원 컴포넌트의 GUID입니다.
         */
        Core::FGuid mId{};

        /**
         * @brief 환경광·방향광·점광원·스포트라이트 중 광원의 종류입니다.
         */
        Engine::ELightType mType{Engine::ELightType::Ambient};
        Engine::EComponentMobility mMobility{Engine::EComponentMobility::Movable};

        /**
         * @brief 광원의 월드 공간 위치입니다.
         */
        FVector mPosition{};

        /**
         * @brief 광원이 비추는 월드 공간 방향입니다.
         */
        FVector mDirection{1.0f, 0.0f, 0.0f};

        /**
         * @brief 광원의 RGBA 색상입니다.
         */
        FVector4 mColor{1.0f, 1.0f, 1.0f, 1.0f};

        /**
         * @brief 광원의 밝기 배율입니다.
         */
        float mIntensity{1.0f};

        /**
         * @brief 점광원·스포트라이트의 영향 반경입니다.
         */
        Core::FLength mAttenuationRadius{mDefaultAttenuationRadius};

        /**
         * @brief 거리에 따른 광원 감쇠 지수입니다.
         */
        float mLightFalloffExponent{2.0f};

        /**
         * @brief 스포트라이트 내부 원뿔의 반각(도)입니다.
         */
        Core::FAngle mInnerConeAngle{mDefaultInnerConeAngle};

        /**
         * @brief 스포트라이트 외부 원뿔의 반각(도)입니다.
         */
        Core::FAngle mOuterConeAngle{mDefaultOuterConeAngle};

        FVector mRectRight{0.0f, 1.0f, 0.0f};
        Core::FLength mSourceWidth{};
        Core::FLength mSourceHeight{};
        Core::FAngle mBarnDoorAngle{};
        Core::FLength mBarnDoorLength{};
        float mSpecularScale{1.0f};

        /**
         * @brief 광원의 표시 여부입니다.
         */
        bool mVisible{true};

        /**
         * @brief 에디터에 표시할 광원 아이콘 텍스처의 비소유 주소입니다.
         */
        CoreUObject::TObjectRef<Asset::UTexture2D> mIcon{};

        /**
         * @brief 광원의 그림자 생성 여부입니다.
         */
        bool mCastShadows{true};

        /**
         * @brief 기본 그림자 맵의 한 변 해상도입니다.
         */
        Uint32 mShadowResolution{1024};

        /**
         * @brief 그림자 해상도 배율입니다.
         */
        float mShadowResolutionScale{1.0f};

        Engine::EShadowBiasMode mShadowBiasMode{Engine::EShadowBiasMode::Manual};

        /**
         * @brief 그림자 깊이 바이어스 단계입니다.
         */
        Engine::EShadowBiasPreset mShadowBiasPreset{Engine::DefaultShadowBiasPreset};

        /**
         * @brief 그림자 경사 바이어스 단계입니다.
         */
        Engine::EShadowBiasPreset mShadowSlopeBiasPreset{Engine::DefaultShadowBiasPreset};

        /**
         * @brief 그림자 경계의 선명도 조절값입니다.
         */
        float mShadowSharpen{};

        /**
         * @brief PCSS 반그림자 계산에 쓰는 점광원·스포트라이트 광원의 반지름(m)입니다.
         */
        Core::FLength mShadowSourceRadius{mDefaultShadowSourceRadius};

        /**
         * @brief PCSS 반그림자 계산에 쓰는 방향광 광원의 각반지름(도)입니다.
         */
        Core::FAngle mShadowSourceAngle{mDefaultShadowSourceAngle};

        /**
         * @brief 방향광 그림자의 캐스케이드 개수입니다.
         */
        Uint32 mCascadeCount{4};

        /**
         * @brief 방향광 그림자의 최대 표시 거리입니다.
         */
        Core::FLength mShadowDistance{mDefaultShadowDistance};

        /**
         * @brief 각 캐스케이드 구간에서 전환에 사용하는 비율입니다.
         */
        float mCascadeTransitionFraction{0.1f};

        float mCascadeDistributionExponent{3.0f};
        float mShadowDistanceFadeoutFraction{0.1f};
        float mShadowBias{0.5f};
        float mShadowSlopeBias{0.5f};
        float mShadowCascadeBiasDistribution{1.0f};
        Uint32 mFarShadowCascadeCount{};
        Core::FLength mFarShadowDistance{mDefaultFarShadowDistance};

        bool mAtmosphereSunLight{};

    private:
        static const Core::FLength mDefaultAttenuationRadius;
        static const Core::FAngle mDefaultInnerConeAngle;
        static const Core::FAngle mDefaultOuterConeAngle;
        static const Core::FLength mDefaultShadowSourceRadius;
        static const Core::FAngle mDefaultShadowSourceAngle;
        static const Core::FLength mDefaultShadowDistance;
        static const Core::FLength mDefaultFarShadowDistance;
    };

}
