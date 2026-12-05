/**
 * @file ULightComponentBase.h
 * @brief 광원의 색상·밝기·표시 상태와 렌더 장면 등록을 관리합니다.
 * @ingroup Engine
 */

#pragma once

#include "CoreUObject/TObjectRef.h"

#include "Engine/Component/USceneComponent.h"
#include "Engine/FLightSceneProxy.h"
#include "ULightComponentBase.generated.h"

namespace Asset {
    class FAssetManager;
}

namespace Engine {

    class FPrimitiveDrawInterface;

    /**
     * @brief 광원의 색상·밝기·표시 상태와 렌더 장면 등록을 관리합니다.
     * @ingroup Engine
     */
    UCLASS(NoFactory)
    class ULightComponentBase : public Engine::USceneComponent {
        GENERATED_BODY()

    public:
        /**
         * @brief ULightComponentBase의 기본 상태를 초기화합니다.
         */
        ULightComponentBase();

        /**
         * @brief 광원을 렌더 장면에서 제거하고 아이콘 자원을 정리합니다.
         */
        ~ULightComponentBase() override;

    public:
        /**
         * @brief 광원의 밝기 배율을 반환합니다.
         * @return 광원의 밝기 배율입니다.
         */
        float GetIntensity() const;

        /**
         * @brief 광원의 밝기 배율을 검증하고 변경합니다.
         * @param[in] Intensity 0 이상인 유한한 밝기 배율입니다.
         * @return 입력값을 수락하고 상태를 갱신하면 true이며 잘못된 값이면 false입니다.
         */
        bool SetIntensity(float Intensity);

        /**
         * @brief 광원의 RGBA 색상을 반환합니다.
         * @return 컴포넌트가 소유한 RGBA 색상 값의 참조입니다.
         */
        const FVector4& GetLightColor() const;

        /**
         * @brief 광원의 RGBA 색상을 검증하고 변경합니다.
         * @param[in] Color 각 성분이 0 이상 1 이하인 유한한 RGBA 색상입니다.
         * @return 입력값을 수락하고 상태를 갱신하면 true이며 잘못된 값이면 false입니다.
         */
        bool SetLightColor(const FVector4& Color);

        /**
         * @brief 현재 컴포넌트의 조명·그림자 설정으로 렌더 프록시를 생성합니다.
         * @return 렌더 장면에 복사할 광원 상태와 아이콘의 비소유 주소입니다.
         */
        virtual Engine::FLightSceneProxy CreateLightProxy() const;

        /**
         * @brief 아이콘 의존성을 갱신하고 현재 광원 프록시를 월드의 렌더 장면에 반영합니다.
         */
        void SynchronizeLight();

        /**
         * @brief 월드 변환을 적용하고 렌더 장면의 광원 위치·방향을 갱신합니다.
         * @param[in] Transform 광원에 적용할 월드 변환입니다.
         * @return 변환을 적용하면 true이며 유효하지 않은 변환이면 false입니다.
         */
        bool SetTransform(const FTransform& Transform) override;
        bool SetMobility(Engine::EComponentMobility Mobility) override;

        /**
         * @brief 렌더 장면의 광원 등록과 아이콘 참조를 해제하고 컴포넌트를 등록 해제합니다.
         */
        void UnregisterComponent() override;

        /**
         * @brief 광원의 방향과 선택된 광원의 반경·원뿔 보조선을 제출합니다.
         * @param[in] Draw 광원 보조선을 제출할 프리미티브 드로 인터페이스입니다.
         * @param[in] Selected 선택된 광원의 영향 범위를 그리려면 true입니다.
         */
        void DrawVisualization(Engine::FPrimitiveDrawInterface& Draw, bool Selected) const;

    private:
        /**
         * @brief 월드에 등록된 광원의 상태를 렌더 장면과 동기화합니다.
         */
        void OnRegister() override;

        /**
         * @brief 소유 액터의 표시 여부 변경을 렌더 장면에 동기화합니다.
         */
        void OnOwnerVisibilityChanged() override;

        /**
         * @brief 광원 종류에 맞는 프로젝트 아이콘 또는 대체 아이콘을 로드합니다.
         * @param[in] Assets 아이콘 또는 재질·텍스처를 해석할 에셋 관리자의 비소유 주소입니다.
         */
        void ResolveIcon(Asset::FAssetManager* Assets);

    private:
        /**
         * @brief 광원의 밝기 배율입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Light", Getter = GetIntensity, Setter = SetIntensity)
        float mIntensity{1.0f};

        /**
         * @brief 광원의 RGBA 색상입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Light", Getter = GetLightColor, Setter = SetLightColor)
        FVector4 mLightColor{1.0f, 1.0f, 1.0f, 1.0f};

        /**
         * @brief 에디터에 표시할 광원 아이콘 텍스처의 비소유 주소입니다.
         */
        CoreUObject::TObjectRef<Asset::UTexture2D> mIcon{};

        /**
         * @brief 현재 아이콘을 제공한 에셋 관리자의 비소유 주소입니다.
         */
        Asset::FAssetManager* mIconAssets{};

        /**
         * @brief 프로젝트에서 아이콘을 찾지 못했을 때 직접 로드한 대체 텍스처의 소유 객체입니다.
         */
        std::unique_ptr<Asset::UTexture2D> mFallbackIcon{};
    };

}
