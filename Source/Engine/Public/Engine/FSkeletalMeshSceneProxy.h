/**
 * @file
 * @brief 스켈레탈 메시와 본 포즈를 렌더링에 전달하는 씬 프록시를 선언합니다.
 * @ingroup Engine
 */

#pragma once

#include "Core/FRevision.h"
#include "Engine/FPrimitiveSceneProxy.h"
#include "PhysicsRuntime/FClothSimulData.h"

#include <span>

namespace Asset {
    class USkeletalMesh;
}

namespace Engine {
    /** @brief 스켈레탈 메시와 객체별 본 포즈 및 천 시뮬레이션 결과를 렌더러에 전달합니다. */
    class FSkeletalMeshSceneProxy final : public Engine::FPrimitiveSceneProxy {
    public:
        /**
         * @brief 스키닝에 필요한 메시 참조와 본 변환의 스냅샷을 구성합니다.
         * @param[in] SkeletalMesh 스키닝할 에셋의 비소유 참조입니다.
         * @param[in] SkinMatrices 바인드 위치를 현재 메시 공간으로 옮기는 본 행렬입니다.
         * @param[in] PoseRevision 본 행렬 업로드에 쓰는 포즈 변경 번호입니다.
         */
        FSkeletalMeshSceneProxy(CoreUObject::TObjectRef<Asset::USkeletalMesh> SkeletalMesh, Core::TArray<FMatrix> SkinMatrices, Core::FRevision PoseRevision);

    public:
        /**
         * @brief 프리미티브가 스키닝 정점 경로를 사용하는 경우 스켈레탈 프록시를 얻습니다.
         * @param[in] Proxy 검사할 프리미티브 씬 프록시입니다.
         * @return 스켈레탈 프록시의 비소유 주소입니다. 다른 정점 경로이면 nullptr입니다.
         */
        static const Engine::FSkeletalMeshSceneProxy* FindSkinnedProxy(const Engine::FPrimitiveSceneProxy& Proxy);
        /**
         * @brief 프리미티브 렌더링에서 스키닝 정점 처리를 선택합니다.
         * @return Skinned 정점 팩토리 유형입니다.
         */
        Engine::EVertexFactoryType GetVertexFactoryType() const override;

        /**
         * @brief 정점 가중치를 포함하는 스켈레탈 메시 참조를 해석합니다.
         * @return 메시의 비소유 주소입니다. 참조가 해석되지 않으면 nullptr입니다.
         */
        Asset::USkeletalMesh* GetSkeletalMesh() const;
        /**
         * @brief 캡처한 포즈의 스키닝 행렬을 조회합니다.
         * @return 프록시가 보관하는 본 행렬 배열의 참조입니다.
         */
        const Core::TArray<FMatrix>& GetSkinMatrices() const;
        /**
         * @brief 스키닝 행렬 스냅샷의 변경 번호를 조회합니다.
         * @return 캡처한 포즈의 변경 번호입니다.
         */
        Core::FRevision GetPoseRevision() const;

        /**
         * @brief 프록시를 다시 만들지 않고 스키닝 행렬과 포즈 개정을 교체합니다.
         * @param[in] SkinMatrices 본 인덱스 순서의 스키닝 행렬입니다.
         * @param[in] PoseRevision 새 포즈 개정입니다.
         */
        void SetPose(std::span<const FMatrix> SkinMatrices, Core::FRevision PoseRevision);

        /**
         * @brief 천 섹션을 그리는 데 필요한 시뮬레이션 결과를 프록시에 복사합니다.
         * @param[in] SimData 천 에셋 번호별 시뮬레이션 결과입니다.
         * @param[in] BlendWeight 스키닝 위치에서 천 위치로 보간할 가중치입니다.
         * @param[in] Revision 천 입자 버퍼 재업로드에 쓰는 변경 번호입니다.
         */
        void SetClothData(const Core::TMap<Index_t, PhysicsRuntime::FClothSimulData>& SimData, float BlendWeight, Core::FRevision Revision);
        /**
         * @brief 마지막에 복사한 천 시뮬레이션 결과를 조회합니다.
         * @return 천 에셋 번호별 스냅샷 맵의 참조입니다.
         */
        const Core::TMap<Index_t, PhysicsRuntime::FClothSimulData>& GetClothSimData() const;
        /**
         * @brief 천 섹션의 최종 위치를 계산할 때 쓰는 보간 가중치를 조회합니다.
         * @return 천 시뮬레이션 기여 비율입니다.
         */
        float GetClothBlendWeight() const;
        /**
         * @brief 천 시뮬레이션 데이터 변경 번호를 조회합니다.
         * @return GPU 데이터 갱신에 사용하는 개정 값입니다.
         */
        Core::FRevision GetClothRevision() const;

    private:
        /**
         * @brief 스키닝할 공유 에셋이며 mMesh는 이 에셋의 바인드 형상을 가리킵니다.
         */
        CoreUObject::TObjectRef<Asset::USkeletalMesh> mSkeletalMesh{};

        /**
         * @brief 이 객체의 바인드 위치를 현재 메시 공간 위치로 옮기는 본 행렬입니다.
         */
        Core::TArray<FMatrix> mSkinMatrices{};

        /**
         * @brief 월드 행렬이 같아도 포즈 업로드와 그림자 무효화를 구분하는 개정입니다.
         */
        Core::FRevision mPoseRevision{};

        /**
         * @brief 천 에셋 번호별 마지막 천 시뮬레이션 결과이며, 천이 없으면 비어 있습니다.
         */
        Core::TMap<Index_t, PhysicsRuntime::FClothSimulData> mClothSimData{};

        /**
         * @brief 천 섹션 정점을 스키닝 위치와 시뮬레이션 위치 사이에서 섞는 비율이며 1이면 시뮬레이션 위치만 씁니다.
         */
        float mClothBlendWeight{};

        /**
         * @brief 천 결과가 같으면 입자 버퍼 업로드를 건너뛰도록 구분하는 개정입니다.
         */
        Core::FRevision mClothRevision{};
    };
}
