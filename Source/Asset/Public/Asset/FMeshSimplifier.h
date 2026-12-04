/**
 * @file FMeshSimplifier.h
 * @brief 정점 버퍼를 그대로 두고 인덱스만 줄여 메시 LOD를 만드는 이차 오차(QEM) 단순화입니다.
 * @ingroup Asset
 */

#pragma once

#include "Core/Types.h"

#include <span>

namespace Asset {

    /**
     * @brief 단순화할 때 서로 합쳐도 되는지 비교하는 정점의 본 영향입니다.
     */
    struct FVertexInfluence {
        Core::TStaticArray<Uint32, 4> mBones{}; ///< 영향을 주는 본 번호입니다.

        Core::TStaticArray<float, 4> mWeights{}; ///< 본 번호 순서의 가중치입니다.
    };

    /**
     * @brief 인덱스 버퍼 단순화 결과입니다.
     */
    struct FMeshSimplifyResult {
        Core::TArray<Uint32> mIndices{}; ///< 원래 정점 번호를 그대로 쓰는 줄어든 삼각형 목록입니다.

        float mError{}; ///< 원래 표면에서 가장 멀리 벗어난 거리의 추정치이며 메시 로컬 단위입니다.
    };

    /**
     * @brief 한 정점을 이웃 정점으로 옮겨 붙이는(half-edge collapse) 방식으로 삼각형 수를 줄입니다.
     * @details meshoptimizer의 meshopt_simplify처럼 정점 버퍼는 바꾸지 않고 인덱스만 새로 만들어, 같은 정점 버퍼 위에 LOD 인덱스 구간을 둘 수 있게 합니다.
     *          열린 가장자리와 UV 이음매(같은 위치의 다른 정점)에 있는 정점은 움직이지 않으므로 실루엣과 텍스처 경계가 유지됩니다.
     * @param[in] Positions 정점 위치입니다.
     * @param[in] Indices 단순화할 삼각형 목록입니다.
     * @param[in] Influences 비어 있지 않으면 본 영향이 크게 다른 정점끼리는 합치지 않습니다.
     * @param[in] TargetIndexCount 목표 인덱스 수입니다.
     * @param[in] MaxError 허용하는 최대 거리 오차이며 메시 로컬 단위입니다.
     * @return 줄어든 인덱스와 실제 최대 오차입니다.
     */
    Asset::FMeshSimplifyResult SimplifyMesh(std::span<const Core::TStaticArray<float, 3>> Positions, std::span<const Uint32> Indices, std::span<const Asset::FVertexInfluence> Influences, std::size_t TargetIndexCount, float MaxError);

}
