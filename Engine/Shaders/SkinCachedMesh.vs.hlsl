// 스킨 캐시가 이미 현재 포즈로 옮긴 위치·법선·접선을 읽으므로 정적 메시와 같은 변환만 합니다.
#include "MeshVertex.hlsli"

FPixelInput VertexMain(FMeshVertexInput Input) {
    return BuildPixelInput(Input);
}
