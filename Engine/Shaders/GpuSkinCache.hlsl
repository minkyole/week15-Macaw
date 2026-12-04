/**
 * @file GpuSkinCache.hlsl
 * @brief 포즈가 바뀐 스켈레탈 메시의 정점을 한 번만 스키닝해 표면·그림자 패스가 공유할 정점 버퍼에 기록합니다.
 */

// include보다 먼저 정의해야 본 팔레트(t10)와 SkinVertex가 컴파일됩니다.
#define MacawSkinned 1
#include "Skinning.hlsl"

/**
 * @brief 디스패치 하나가 처리할 정점 수입니다.
 */
cbuffer SkinCacheConstants : register(b0) {
    uint VertexCount;
    uint3 SkinCachePadding;
};

/**
 * @brief 바인드 포즈 위치이며 정점당 float3(12바이트)입니다.
 */
ByteAddressBuffer BindPositions : register(t0);

/**
 * @brief 바인드 포즈 법선 float3과 접선 float4이며 정점당 28바이트입니다.
 */
ByteAddressBuffer BindTangents : register(t1);

/**
 * @brief 본 인덱스 uint4와 가중치 float4이며 정점당 32바이트입니다.
 */
ByteAddressBuffer SkinWeights : register(t2);

/**
 * @brief 현재 포즈의 메시 공간 위치이며 입력 슬롯 0에 그대로 연결됩니다.
 */
RWByteAddressBuffer SkinnedPositions : register(u0);

/**
 * @brief 현재 포즈의 법선과 접선이며 입력 슬롯 1에 그대로 연결됩니다.
 */
RWByteAddressBuffer SkinnedTangents : register(u1);

/**
 * @brief 스레드 하나가 정점 하나를 SkinnedMesh.vs.hlsl과 같은 SkinVertex로 변형합니다.
 * @param DispatchId 전역 스레드 번호이며 x가 정점 번호입니다.
 */
[numthreads(64, 1, 1)]
void ComputeMain(uint3 DispatchId : SV_DispatchThreadID) {
    const uint Vertex = {DispatchId.x};

    if (Vertex >= VertexCount) {
        return;
    }

    const uint PositionAddress = {Vertex * 12};
    const uint TangentAddress = {Vertex * 28};
    const uint WeightAddress = {Vertex * 32};

    float3 Position = {asfloat(BindPositions.Load3(PositionAddress))};
    float3 Normal = {asfloat(BindTangents.Load3(TangentAddress))};
    float4 Tangent = {asfloat(BindTangents.Load4(TangentAddress + 12))};
    const uint4 BoneIndices = {SkinWeights.Load4(WeightAddress)};
    const float4 Weights = {asfloat(SkinWeights.Load4(WeightAddress + 16))};

    SkinVertex(Position, Normal, Tangent, BoneIndices, Weights);

    SkinnedPositions.Store3(PositionAddress, asuint(Position));
    SkinnedTangents.Store3(TangentAddress, asuint(Normal));
    SkinnedTangents.Store4(TangentAddress + 12, asuint(Tangent));
}
