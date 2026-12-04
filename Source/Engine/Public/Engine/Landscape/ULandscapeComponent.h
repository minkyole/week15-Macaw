/**
 * @file
 * @brief 높이맵으로 변형되는 지형 타일의 등록, 배치와 적중 검사를 선언합니다.
 * @ingroup Engine
 */

#pragma once

#include "Asset/FDeferredAssetLoad.h"

#include "Core/Literals/QuantityTypes.h"
#include "Core/Math/FBox.h"
#include "CoreUObject/TObjectRef.h"
#include "Engine/Component/UPrimitiveComponent.h"
#include "Engine/Landscape/FLandscapeHeightmapRegion.h"
#include "Engine/Landscape/FLandscapeSection.h"
#include "Engine/Landscape/FLandscapeWeightmapData.h"
#include "ULandscapeComponent.generated.h"

struct FRay;

namespace Engine {

    inline constexpr Core::FLength LandscapeQuadSize{Core::FLength::FromBase(1.0f)}; ///< 로컬 지형 쿼드 한 변의 길이이며 1미터입니다.

    class ULandscapeHeightfieldCollisionComponent;
    class ULandscapeSubsystem;

    /** @brief 타일 좌표와 높이맵 영역을 바탕으로 지형 한 조각을 배치하고 씬에 제출합니다. */
    UCLASS()
    class ULandscapeComponent final : public Engine::UPrimitiveComponent {
        GENERATED_BODY()

    public:
        ULandscapeComponent();

    public:
        /**
         * @brief 내장 프리미티브 메시 종류가 없음을 표시합니다.
         * @return 커스텀 격자 메시를 사용하는 EPrimitiveType::Count입니다.
         */
        Engine::EPrimitiveType GetPrimitiveType() const override;
        /**
         * @brief 타일의 원본 해상도 피킹용 평면 격자 메시를 조회합니다.
         * @return 컴포넌트가 공유 소유하는 메시의 비소유 주소입니다. 준비되기 전에는 nullptr입니다.
         */
        Asset::UStaticMesh* GetStaticMesh() const override;
        /**
         * @brief 타일의 홀을 제외한 평면 격자 데이터를 조회합니다.
         * @return 격자 메시 데이터의 참조입니다. 메시가 없으면 빈 데이터입니다.
         */
        const Asset::FMeshData& GetMeshData() const override;
        /**
         * @brief 높이가 반영된 타일의 경계를 월드 좌표로 변환합니다.
         * @return 월드 경계 상자입니다. 렌더 리소스가 없으면 기반 컴포넌트의 경계를 반환합니다.
         */
        FBox GetWorldBounds() const override;
        /**
         * @brief 높이 샘플로 복원한 타일 삼각형과 광선을 교차 검사합니다.
         * @param[in] Ray 월드 공간 광선입니다.
         * @param[in,out] Distance 검사할 최대 광선 매개변수입니다. 더 가까운 표면에 적중하면 해당 매개변수로 갱신합니다.
         * @return 타일 표면에 적중했으면 true입니다.
         */
        bool Raycast(const FRay& Ray, float& Distance) const;
        /**
         * @brief 격자와 높이맵의 수명을 유지하는 렌더 프록시를 구성합니다.
         * @return 새 씬 프록시의 단독 소유권입니다. 필요한 리소스가 없으면 빈 포인터입니다.
         */
        std::unique_ptr<Engine::FPrimitiveSceneProxy> CreateSceneProxy() const override;
        /**
         * @brief 타일을 렌더링하는 데 필요한 두 리소스의 준비 상태를 확인합니다.
         * @return 격자 메시가 있고 높이맵 참조가 유효하면 true입니다.
         */
        bool ShouldCreateRenderState() const override;

        Engine::ULandscapeHeightfieldCollisionComponent* GetCollisionComponent() const;

        /**
         * @brief 타일을 변형하는 높이맵 샘플 범위를 조회합니다.
         * @return 컴포넌트가 보관하는 높이맵 영역의 참조입니다.
         */
        const Engine::FLandscapeHeightmapRegion& GetHeightmapRegion() const;
        /** @brief 타일에 구운 가중치 텍스처와 머티리얼별 채널 배치를 반환합니다. */
        const Engine::FLandscapeWeightmapData& GetWeightmapData() const;

        /** @brief 타일의 충돌 쿼드를 시작 꼭짓점에서 반대편 꼭짓점으로 나눌지 반환합니다. */
        bool UsesCollisionTessFlag() const;

        /** @brief 로컬 쿼드에서 PhysX 재질 슬롯 0과 1에 대응하는 두 홀 비트를 조회합니다. */
        Uint8 GetQuadHoleMask(Uint32 X, Uint32 Y) const;

        /**
         * @brief 쿼드별 홀 마스크를 저장하고 등록된 타일의 렌더링과 충돌을 갱신합니다.
         * @param[in] QuadHoleMasks 로컬 Y, X 순서로 배치한 쿼드당 1바이트입니다. 빈 배열로 전체를 복원합니다.
         * @return 배열 크기와 비트가 유효하고 격자 갱신이 가능하면 true입니다.
         */
        bool SetQuadHoleMasks(Core::TArray<Uint8> QuadHoleMasks);

        /**
         * @brief 전체 지형에서 타일의 X축 위치를 조회합니다.
         * @return X 타일 좌표입니다.
         */
        Int32 GetTileX() const;
        /**
         * @brief 타일의 X 좌표와 등록 정보를 갱신합니다.
         * @param[in] X 음수가 아닌 새 X 타일 좌표입니다.
         * @return 좌표를 수락했으면 true입니다.
         */
        bool SetTileX(Int32 X);
        /**
         * @brief 전체 지형에서 타일의 Y축 위치를 조회합니다.
         * @return Y 타일 좌표입니다.
         */
        Int32 GetTileY() const;
        /**
         * @brief 타일의 Y 좌표와 등록 정보를 갱신합니다.
         * @param[in] Y 음수가 아닌 새 Y 타일 좌표입니다.
         * @return 좌표를 수락했으면 true입니다.
         */
        bool SetTileY(Int32 Y);

        /**
         * @brief 타일에 저장된 섹션 배치를 조회합니다.
         * @return 로컬 섹션 좌표 목록의 참조입니다.
         */
        const Core::TArray<Engine::FLandscapeSection>& GetSections() const;
        /**
         * @brief 타일에 기록할 섹션 배치를 교체합니다.
         * @param[in] Sections 타일 안의 섹션 좌표 목록입니다.
         */
        void SetSections(Core::TArray<Engine::FLandscapeSection> Sections);
        /**
         * @brief 다음 컴포넌트 등록에서 사용할 격자 해상도를 저장합니다.
         * @param[in] Quads 타일 한 변의 쿼드 수입니다.
         */
        void SetQuadsPerSide(Uint32 Quads);

    private:
        friend class ALandscapeProxy;
        friend class ALandscapeStreamingProxy; ///< 프록시가 영역 원점 변경 후 소유 타일을 재배치할 수 있게 합니다.
        friend class ULandscapeHeightfieldCollisionComponent;

        /** @brief 렌더 격자를 확보하고 타일 배치와 월드 지형 인덱스를 갱신합니다. */
        void OnRegister() override;
        /** @brief 월드 인덱스에서 타일을 제거하고 높이맵과 격자 참조를 해제합니다. */
        void OnUnregister() override;
        /**
         * @brief 타일을 기존 좌표에서 제거하고 새 좌표로 배치하고 등록합니다.
         * @param[in] X 새 X 타일 좌표입니다.
         * @param[in] Y 새 Y 타일 좌표입니다.
         * @return 두 좌표가 음수가 아니면 true입니다.
         */
        bool SetTileCoordinates(Int32 X, Int32 Y);
        /**
         * @brief 컴포넌트가 속한 월드의 지형 인덱스를 조회합니다.
         * @return 월드가 소유하는 서브시스템의 비소유 주소입니다. 조회할 수 없으면 nullptr입니다.
         */
        Engine::ULandscapeSubsystem* GetLandscapeSubsystem() const;
        /** @brief 타일의 높이맵과 배치를 갱신합니다. */
        void UpdateTile();
        void RefreshHeightmap(const Engine::FLandscapeHeightEncoding& Encoding, bool HeightsChanged);
        void FinishHeightmapCollision();
        /** @brief 홀 마스크를 검증하고 원본 해상도의 피킹 격자를 준비합니다. */
        bool BuildPickingGrid(const Core::TArray<Uint8>& QuadHoleMasks, std::shared_ptr<Asset::UStaticMesh>& Grid) const;
        /** @brief 필요하면 프록시 루트에 부착하고 영역 원점을 기준으로 타일을 배치합니다. */
        void UpdateTilePlacement();

    private:
        UPROPERTY(Serialize)
        Core::FString mMaterialPath{}; ///< 이 지형 타일에 적용할 표면 재질의 프로젝트 상대 경로입니다.
        mutable Asset::FDeferredAssetLoad mMaterialLoad{};

        UPROPERTY(Edit, Serialize, Category = "Landscape", Getter = GetTileX, Setter = SetTileX)
        Int32 mTileX{}; ///< 전체 지형의 X 타일 좌표입니다.

        UPROPERTY(Edit, Serialize, Category = "Landscape", Getter = GetTileY, Setter = SetTileY)
        Int32 mTileY{}; ///< 전체 지형의 Y 타일 좌표입니다.

        UPROPERTY(Serialize)
        Core::TArray<Engine::FLandscapeSection> mSections{}; ///< 타일 내부의 섹션 좌표 목록입니다.

        UPROPERTY(Serialize)
        Uint32 mQuadsPerSide{}; ///< 등록 시 확보할 평면 격자의 한 변 쿼드 수입니다.

        UPROPERTY(Serialize)
        Core::TArray<Uint8> mQuadHoleMasks{}; ///< 로컬 쿼드별 삼각형 홀 비트입니다. 빈 배열은 전체가 막힌 지형입니다.

        std::shared_ptr<Asset::UStaticMesh> mBaseGrid{}; ///< 원본 격자와 타일 전체 경계를 유지합니다.
        std::shared_ptr<Asset::UStaticMesh> mGrid{}; ///< 원본 해상도에서 피킹에 사용하는 홀 필터링 격자입니다.
        bool mHeightmapCollisionDirty{};
        Engine::FLandscapeHeightmapRegion mHeightmapRegion{}; ///< 높이맵 텍스처에서 이 타일이 읽는 영역입니다.
        Engine::FLandscapeWeightmapData mWeightmapData{}; ///< 타일 등록 중 생성한 가중치 리소스입니다.
        CoreUObject::TObjectRef<Engine::ULandscapeHeightfieldCollisionComponent> mCollisionComponent{};
        FBox mLocalBounds{}; ///< 높이맵을 적용한 타일의 로컬 경계 상자입니다.
    };

}
