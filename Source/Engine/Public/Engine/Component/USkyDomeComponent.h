/**
 * @file
 * @brief 스카이돔 렌더링에 사용할 에셋과 설정을 보관하는 컴포넌트를 선언합니다.
 * @ingroup Engine
 */

#pragma once

#include "Asset/FDeferredAssetLoad.h"

#include "CoreUObject/TObjectRef.h"
#include "Engine/Component/USceneComponent.h"
#include "USkyDomeComponent.generated.h"

namespace Asset {
    class UTexture2D;
}

namespace Engine {

    /** @brief 파노라마 텍스처 경로와 월드 회전을 스카이돔 패스에 연결합니다. */
    UCLASS()
    class USkyDomeComponent final : public Engine::USceneComponent {
        GENERATED_BODY()

    public:
        /** @brief 기본 엔진 파노라마 경로로 스카이돔 컴포넌트를 초기화합니다. */
        USkyDomeComponent() = default;
        /** @brief 스카이돔 프록시와 월드 등록을 정리합니다. */
        ~USkyDomeComponent() override;

    public:
        /**
         * @brief 저장할 파노라마 텍스처 경로를 조회합니다.
         * @return 컴포넌트가 보관하는 에셋 경로의 참조입니다.
         */
        const Core::FString& GetPanoramaPath() const;
        /**
         * @brief 에셋 경로를 검증하고 파노라마 참조 및 씬 프록시를 갱신합니다.
         * @param[in] Path 엔진 또는 프로젝트 콘텐츠의 텍스처 경로입니다. 빈 문자열로 참조를 해제합니다.
         * @return 경로를 수락했으면 true입니다. 연결된 에셋 관리자에서 로드할 수 없으면 false입니다.
         */
        bool SetPanoramaPath(const Core::FString& Path);

        /**
         * @brief 씬 컴포넌트의 변환을 적용하고 파노라마의 월드 회전을 갱신합니다.
         * @param[in] Transform 적용할 월드 변환입니다.
         * @return 변환 적용에 성공하면 true입니다.
         */
        bool SetTransform(const FTransform& Transform) override;
        /** @brief 스카이돔 프록시를 제거하고 파노라마 참조와 기반 등록을 정리합니다. */
        void UnregisterComponent() override;

        /** @brief 저장된 경로에서 파노라마를 다시 로드하고 씬 프록시를 갱신합니다. */
        void ResolvePanorama();
        /** @brief 월드 씬에 현재 파노라마, 회전과 가시성을 제출합니다. */
        void SynchronizeSkyDome();

    private:
        /** @brief 월드 등록 시 저장된 파노라마 경로를 해석합니다. */
        void OnRegister() override;
        /** @brief 소유 액터의 가시성 변경을 스카이돔 프록시에 전달합니다. */
        void OnOwnerVisibilityChanged() override;

        /**
         * @brief 월드의 에셋 관리자로 파노라마 텍스처를 로드합니다.
         * @param[in] Path 텍스처 에셋의 UTF-8 경로입니다.
         * @return 로드한 텍스처의 비소유 주소입니다. 경로가 비어 있거나 로드할 수 없으면 nullptr입니다.
         */
        Asset::UTexture2D* LoadPanorama(const Core::FString& Path);

    private:
        UPROPERTY(Edit, Serialize, Category = "Settings", Name = "Panorama", Getter = GetPanoramaPath, Setter = SetPanoramaPath, Meta = (AssetType = "Texture"))
        Core::FString mPanoramaPath{"/Engine/Sky/Epic_BlueSunset_EquiRect_flat.dds.masset"}; ///< 씬에 저장할 파노라마 텍스처 에셋 경로입니다.

        CoreUObject::TObjectRef<Asset::UTexture2D> mPanorama{}; ///< 월드의 에셋 관리자가 소유한 파노라마 텍스처의 비소유 참조입니다.
        Asset::FDeferredAssetLoad mPanoramaLoad{};
    };

}
