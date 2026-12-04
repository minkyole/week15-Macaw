/**
 * @file Depth.hlsl
 * @brief 그림자 아틀라스에 메시 깊이만 기록하는 깊이 전용 패스 셰이더입니다.
 */

#include "ViewConstants.hlsli"
#include "Skinning.hlsl"
#include "Cloth.hlsl"
#include "DirectionalShadowDepth.hlsli"

/**
 * @brief 비인스턴스 드로에서 사용하는 메시 객체의 월드 행렬 상수입니다.
 */
cbuffer ObjectConstants : register(b0) {
    /**
     * @brief 객체 로컬 좌표를 월드 공간으로 변환하는 행 우선 행렬입니다.
     */
    row_major float4x4 World;
    row_major float4x4 WorldInverse;
};

/**
 * @brief 깊이 패스 정점 셰이더가 읽는 위치와 인스턴스 월드 행렬 입력입니다.
 */
struct FDepthInput {
#ifdef MacawSkinned
    /**
     * @brief 베이스 패스와 동일한 본 인덱스입니다.
     */
    uint4 mBoneIndices : BLENDINDICES;
    /**
     * @brief 베이스 패스와 동일한 정점별 가중치입니다.
     */
    float4 mBoneWeights : BLENDWEIGHT;
#endif
#ifdef MacawCloth
    /**
     * @brief 베이스 패스와 같은 천 정점 정보를 찾을 메시 정점 번호입니다.
     */
    uint mVertexId : SV_VertexID;
#endif
    /**
     * @brief 정점의 로컬 공간 위치입니다.
     */
    float3 mPosition : POSITION;
    float3 mNormal : NORMAL;

#ifdef MacawInstanced
    /**
     * @brief 인스턴스 월드 행렬의 첫 번째 행입니다.
     */
    float4 mWorld0 : INSTANCE_WORLD0;

    /**
     * @brief 인스턴스 월드 행렬의 두 번째 행입니다.
     */
    float4 mWorld1 : INSTANCE_WORLD1;

    /**
     * @brief 인스턴스 월드 행렬의 세 번째 행입니다.
     */
    float4 mWorld2 : INSTANCE_WORLD2;

    /**
     * @brief 인스턴스 월드 행렬의 네 번째 행입니다.
     */
    float4 mWorld3 : INSTANCE_WORLD3;
    float4 mInverse0 : INSTANCE_INVERSE0;
    float4 mInverse1 : INSTANCE_INVERSE1;
    float4 mInverse2 : INSTANCE_INVERSE2;
#endif
};

/**
 * @brief 로컬 위치를 현재 깊이 패스의 클립 공간으로 변환합니다.
 * @param Input 정점 위치와 인스턴스 월드 행렬입니다.
 * @return 깊이 패스 클립 공간 위치입니다.
 */
float4 VertexMain(FDepthInput Input) : SV_POSITION {
    float3 Normal = {Input.mNormal};
#if defined(MacawSkinned) || defined(MacawCloth)
    float4 Tangent = {(float4)0};
#endif

#ifdef MacawSkinned
    // 그림자도 현재 포즈의 위치를 사용하여 본체와 실루엣을 일치시킵니다.
    SkinVertex(Input.mPosition, Normal, Tangent, Input.mBoneIndices, Input.mBoneWeights);
#endif
#ifdef MacawCloth
    // 천 섹션의 그림자도 본체와 같은 천 모양을 따릅니다.
    BlendClothVertex(Input.mVertexId, Input.mPosition, Normal, Tangent);
#endif
#ifdef MacawInstanced
    row_major float4x4 ObjectWorld = {float4x4(Input.mWorld0, Input.mWorld1, Input.mWorld2, Input.mWorld3)};
    const float3x3 ObjectInverse = {float3x3(Input.mInverse0.xyz, Input.mInverse1.xyz, Input.mInverse2.xyz)};
#else
    row_major float4x4 ObjectWorld = {World};
    const float3x3 ObjectInverse = {(float3x3)WorldInverse};
#endif

    const float4 Clip = {mul(mul(float4(Input.mPosition, 1.0f), ObjectWorld), ViewProjection)};
    return ApplyDirectionalShadowDepth(Clip, Normal, ObjectInverse);
}

/**
 * @brief 뷰포트 전체를 덮는 삼각형을 최대 깊이에 그려 시저 영역의 깊이만 지웁니다.
 * @param Index 0~2의 정점 번호입니다.
 * @return 깊이가 1인 클립 공간 위치입니다.
 */
float4 ClearMain(uint Index : SV_VertexID) : SV_POSITION {
    const float2 UV = float2((Index << 1) & 2, Index & 2);

    return float4(UV * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 1.0f, 1.0f);
}

/**
 * @brief 정적 캐스터만 그려 둔 캐스케이드 깊이이며, 아틀라스 블록과 같은 크기·배치입니다.
 */
Texture2D<float> CachedShadowDepth : register(t0);

struct FCopyVertexOutput {
    float4 mPosition : SV_POSITION;
    float2 mUV : TEXCOORD0;
};

/**
 * @brief 뷰포트(아틀라스 블록) 전체를 덮는 삼각형과 블록 안 0~1 좌표를 만듭니다.
 */
FCopyVertexOutput CopyVertexMain(uint Index : SV_VertexID) {
    FCopyVertexOutput Output = {(FCopyVertexOutput)0};
    Output.mUV = float2((Index << 1) & 2, Index & 2);
    Output.mPosition = float4(Output.mUV * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return Output;
}

/**
 * @brief 캐시한 정적 깊이를 아틀라스 블록에 그대로 씁니다. 깊이 버퍼는 영역 복사가 막혀 있어 픽셀 셰이더로 옮깁니다.
 * @details 픽셀 중심의 UV × 크기를 내림하면 블록 안 픽셀 번호와 같습니다.
 */
float CopyPixelMain(FCopyVertexOutput Input) : SV_DEPTH {
    uint Width = {0};
    uint Height = {0};
    CachedShadowDepth.GetDimensions(Width, Height);
    const uint2 Pixel = {min(uint2(Input.mUV * float2(Width, Height)), uint2(Width - 1, Height - 1))};
    return CachedShadowDepth.Load(int3(Pixel, 0));
}
