/**
 * @file
 * @brief 씬 프록시별 정점 처리 경로를 선택하는 유형을 선언합니다.
 * @ingroup Engine
 */

#pragma once

namespace Engine {
    /** @brief 렌더 장면에서 프리미티브의 지오메트리에 맞는 정점 팩토리를 선택합니다. */
    enum class EVertexFactoryType {
        Static, ///< 인스턴싱할 수 있는 정적 메시 경로입니다.
        Skinned, ///< 본 가중치로 정점을 변형하는 스켈레탈 메시 경로입니다.
        Particle, ///< 파티클별 변환과 속성을 사용하는 메시 파티클 경로입니다.
        Landscape, ///< 높이맵 샘플로 정점 높이와 법선을 복원하는 지형 경로입니다.
        SkinCached ///< GPU 스킨 캐시가 미리 변형한 정점 버퍼를 읽는 스켈레탈 메시 경로이며, 렌더러만 고릅니다.
    };
}
