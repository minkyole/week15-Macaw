/**
 * @file FKAggregateGeom.h
 * @brief 하나의 바디를 구성하는 단순 충돌 형상 묶음입니다.
 * @ingroup PhysicsRuntime
 */

#pragma once

#include "Core/Math/FBox.h"
#include "Core/Types.h"
#include "Core/ReflectionMacros.h"
#include "PhysicsRuntime/FKSphereElem.h"
#include "PhysicsRuntime/FKBoxElem.h"
#include "PhysicsRuntime/FKSphylElem.h"
#include "PhysicsRuntime/FKConvexElem.h"

#include <optional>

#include "FKAggregateGeom.generated.h"

namespace PhysicsRuntime {

    /**
     * @brief 하나의 바디를 구성하는 단순 충돌 형상 묶음입니다.
     * @details 모든 형상은 같은 바디 로컬 공간을 공유하며, 바디를 만들 때 각각 하나의 PhysX 형상이 됩니다.
     * @ingroup PhysicsRuntime
     */
    USTRUCT()
    struct FKAggregateGeom {
        GENERATED_BODY()

    public:

        /**
         * @brief 포함한 모든 형상의 개수를 반환합니다.
         * @return 구·상자·캡슐·볼록 형상 개수의 합입니다.
         */
        Index_t GetElementCount() const;

        /**
         * @brief 포함한 형상이 없는지 검사합니다.
         * @return 형상이 하나도 없으면 true입니다.
         */
        bool IsEmpty() const;

        std::optional<FBox> CalcAABB(const FMatrix& LocalToWorld) const;

        /**
         * @brief 월드 광선이 형상 중 하나와 처음 만나는 거리를 찾습니다.
         * @param[in] LocalToWorld 바디 로컬 공간을 월드로 옮기는 행렬입니다.
         * @param[in] Origin 월드 광선 시작점입니다.
         * @param[in] Direction 정규화한 월드 광선 방향입니다.
         * @param[in,out] Distance 검사할 최대 거리이며, 더 가까운 교차를 찾으면 그 거리로 바뀝니다.
         * @param[in] IncludeEnd 최대 거리와 정확히 같은 교차도 인정할지 여부입니다.
         * @return Distance보다 가까운 교차를 찾았으면 true이며, 시작점이 구·박스·캡슐 안이면 거리 0으로 맞습니다.
         */
        bool Raycast(const FMatrix& LocalToWorld, const FVector& Origin, const FVector& Direction, float& Distance, bool IncludeEnd) const;

    public:

        /**
         * @brief 구 충돌 형상 목록입니다.
         */
        UPROPERTY(Serialize)
        Core::TArray<PhysicsRuntime::FKSphereElem> mSphereElems{};

        /**
         * @brief 상자 충돌 형상 목록입니다.
         */
        UPROPERTY(Serialize)
        Core::TArray<PhysicsRuntime::FKBoxElem> mBoxElems{};

        /**
         * @brief 캡슐 충돌 형상 목록입니다.
         */
        UPROPERTY(Serialize)
        Core::TArray<PhysicsRuntime::FKSphylElem> mSphylElems{};

        /**
         * @brief 볼록 다면체 충돌 형상 목록입니다.
         */
        UPROPERTY(Serialize)
        Core::TArray<PhysicsRuntime::FKConvexElem> mConvexElems{};
    };

}
