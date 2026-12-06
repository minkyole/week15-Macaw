/**
 * @file UberLit.hlsli
 * @brief 재질을 평가해 G-buffer 또는 단일 컬러 출력으로 기록합니다.
 */

#include "LightingCommon.hlsli"

#if defined(MACAW_LANDSCAPE_SPLAT) && !defined(MACAW_MATERIAL_GRAPH)
#include "LandscapeSplat.hlsli"
#endif

#if !defined(MACAW_GBUFFER)
#include "PixelLighting.hlsli"
#endif

struct FSurfaceMaterial {
    float4 mColor;
    float3 mNormal;
    float3 mSpecularTint;
    float3 mEmissive;
    float3 mReflectionTint;
#if defined(MACAW_PHYSICALLY_BASED)
    float mRoughness;
    float mMetallic;
    float mOcclusion;
#endif
#if defined(MACAW_WORLD_ALIGNED_LAYER)
    float mLayerWeight;
#endif
};

#if defined(MACAW_WORLD_ALIGNED_LAYER)
float EvaluateWorldAlignedLayer(float3 WorldPosition, float3 Normal) {
    const float3 Position = {WorldPosition * LayerMaskParameters.x};
    const float3 Dx = {ddx(Position)};
    const float3 Dy = {ddy(Position)};
    const float3 Weights = {Normal * Normal};
    const uint Channel = {(uint)LayerMaskParameters.z};
    float Mask = {0.0f};

    [branch]
    if (Weights.x > 0.0001f) {
        Mask += LayerMaskTexture.SampleGrad(MaterialSampler, Position.yz, Dx.yz, Dy.yz)[Channel] * Weights.x;
    }

    [branch]
    if (Weights.y > 0.0001f) {
        Mask += LayerMaskTexture.SampleGrad(MaterialSampler, Position.xz, Dx.xz, Dy.xz)[Channel] * Weights.y;
    }

    [branch]
    if (Weights.z > 0.0001f) {
        Mask += LayerMaskTexture.SampleGrad(MaterialSampler, Position.xy, Dx.xy, Dy.xy)[Channel] * Weights.z;
    }

    return 1.0f - saturate(Mask * LayerMaskParameters.y);
}
#endif

/**
 * @brief 재질과 텍스처로 픽셀 하나의 표면 색과 법선을 구합니다.
 * @param Input 래스터라이저가 보간한 정점 출력입니다.
 * @param IsFrontFace 카메라를 향한 앞면이면 true입니다. 양면 재질의 뒷면이면 false입니다.
 * @return 조명 계산에 쓸 표면 값입니다.
 */
FSurfaceMaterial ReadSurfaceMaterial(FPixelInput Input, bool IsFrontFace) {
    FSurfaceMaterial Surface = {(FSurfaceMaterial)0};
    float2 UV = {Input.mUV};
#if defined(MACAW_PHYSICALLY_BASED)
    UV *= PhysicallyBasedParameters.w;
#endif

#if defined(MACAW_LANDSCAPE_SPLAT) && !defined(MACAW_MATERIAL_GRAPH)
    if (LandscapeWeightmapEnabled != 0u) {
        float3 Albedo;
        EvaluateLandscapeSplat(Input, Albedo, Surface.mNormal);
        Surface.mColor = BaseColor * Input.mColor * float4(Albedo, 1.0f);
    } else
#endif
    {
        Surface.mNormal = SafeNormal(Input.mNormal);

#if defined(MACAW_MATERIAL_GRAPH)
        float3 GraphBaseColor;
        float3 GraphNormal = {0.0f, 0.0f, 1.0f};
        EvaluateMaterialGraph(Input, GraphBaseColor, Surface.mEmissive, GraphNormal);
        Surface.mColor = float4(GraphBaseColor, 1.0f);

#if defined(MACAW_MATERIAL_GRAPH_NORMAL)
        const float3 WorldNormal = {TangentSpaceToWorldNormal(Input.mNormal, Input.mTangent, GraphNormal)};
        Surface.mNormal = dot(WorldNormal, WorldNormal) > 0.0f ? WorldNormal : Surface.mNormal;
#endif
#else
        const float4 Albedo = {BaseColorTexture.Sample(MaterialSampler, UV)};
        Surface.mColor = BaseColor * Input.mColor * Albedo;

#if defined(MACAW_WORLD_ALIGNED_LAYER)
        const float2 UvDx = {ddx(UV)};
        const float2 UvDy = {ddy(UV)};
        [branch]
        if (LayerColorAndSource.w > 0.0f) {
            Surface.mLayerWeight = EvaluateWorldAlignedLayer(Input.mWorldPosition, Surface.mNormal);
            float3 Layer = {LayerColorAndSource.rgb};
            [branch]
            if (LayerColorAndSource.w == 1.0f) {
                Layer *= Albedo.rgb;
            } else if (LayerColorAndSource.w == 2.0f && Surface.mLayerWeight > 0.0f) {
                Layer *= LayerColorTexture.SampleGrad(MaterialSampler, UV, UvDx, UvDy).rgb;
            }

            Surface.mColor.rgb = lerp(Surface.mColor.rgb, Layer * Input.mColor.rgb, Surface.mLayerWeight);
        }
#endif
#endif

#if defined(MACAW_PREVIEW_FLOOR)
        Surface.mColor.rgb *= PreviewFloorGrid(Input.mUV, Surface.mNormal.z);
#endif

#if defined(HAS_NORMAL_MAP)
        Surface.mNormal = MappedNormal(Surface.mNormal, Input.mTangent, NormalMapTexture.Sample(MaterialSampler, UV).xyz);
#endif
    }

    // 양면 재질의 뒷면은 법선이 카메라 반대쪽을 보므로 뒤집어 뒷면도 앞면처럼 빛을 받게 합니다. 한쪽 면 재질은 뒷면을 그리지 않습니다.
    if (!IsFrontFace) {
        Surface.mNormal = -Surface.mNormal;
    }

#if !defined(MACAW_UNLIT) && !defined(WORLD_NORMAL)
    Surface.mSpecularTint = SpecularColor.rgb;
#if !defined(MACAW_MATERIAL_GRAPH)
    Surface.mEmissive = EmissiveColor.rgb;

#if defined(MACAW_PHYSICALLY_BASED)
    float3 ORM = {float3(1.0f, 1.0f, 1.0f)};
    [branch]
    if (TextureFlags.w > 0.0f) {
        ORM = ORMTexture.Sample(MaterialSampler, UV).rgb;
    }

    float Roughness = {TextureFlags.w < 0.0f ? 0.5f : ORM.g * PhysicallyBasedParameters.x};
#if defined(MACAW_WORLD_ALIGNED_LAYER)
    Roughness *= lerp(1.0f, LayerMaskParameters.w, Surface.mLayerWeight);
#endif
    Surface.mRoughness = clamp(Roughness, 0.045f, 1.0f);
    Surface.mMetallic = TextureFlags.w < 0.0f ? 0.0f : saturate(ORM.b * PhysicallyBasedParameters.y);
    Surface.mOcclusion = lerp(1.0f, ORM.r, PhysicallyBasedParameters.z);
    Surface.mSpecularTint = lerp(0.08f * SurfaceParameters.x, Surface.mColor.rgb, Surface.mMetallic);
#else
    if (TextureFlags.x > 0.0f) {
        Surface.mSpecularTint *= SpecularTexture.Sample(MaterialSampler, UV).rgb;
    }
#endif

    if (TextureFlags.y > 0.0f) {
        Surface.mEmissive *= EmissiveTexture.Sample(MaterialSampler, UV).rgb;
    }

#if defined(MACAW_PBR_REFLECTION_TEXTURE) && !defined(LIGHTING_MODEL_LAMBERT)
    [branch]
    if (TextureFlags.z > 0.0f && SurfaceParameters.w > 0.0f) {
        const float3 ViewDirection = {SafeNormal(CameraAndLightCount.xyz - Input.mWorldPosition)};
        const float3 Reflected = {reflect(-ViewDirection, Surface.mNormal)};
        const float OneMinusNoV = {1.0f - saturate(dot(ViewDirection, Surface.mNormal))};
        const float FresnelPower = {OneMinusNoV * OneMinusNoV * OneMinusNoV * OneMinusNoV * OneMinusNoV};
        const float3 Fresnel = {lerp(Surface.mSpecularTint, max(Surface.mSpecularTint, 1.0f - Surface.mRoughness), FresnelPower)};
        uint Width = {0u};
        uint Height = {0u};
        uint Levels = {0u};
        ReflectionTexture.GetDimensions(0, Width, Height, Levels);
        const float Mip = {Surface.mRoughness * (float)(max(Levels, 1u) - 1u)};
        const float PoleMargin = {0.5f / max((float)Height * exp2(-ceil(Mip)), 1.0f)};
        const float2 ReflectionUV = {float2(atan2(Reflected.y, Reflected.x) * 0.159154943f + 0.5f, clamp(acos(clamp(Reflected.z, -1.0f, 1.0f)) * 0.318309886f, PoleMargin, 1.0f - PoleMargin))};
        Surface.mEmissive += ReflectionTexture.SampleLevel(MaterialSampler, ReflectionUV, Mip).rgb * Fresnel * ReflectionColor.rgb * SurfaceParameters.w * Surface.mOcclusion;
    }
#endif

#if (defined(LIGHTING_MODEL_PHONG) || defined(LIGHTING_MODEL_GOURAUD)) && !defined(MACAW_PHYSICALLY_BASED)
    Surface.mReflectionTint = ReflectionColor.rgb * SurfaceParameters.w;

    if (TextureFlags.z > 0.0f) {
        const float3 ViewDirection = {SafeNormal(CameraAndLightCount.xyz - Input.mWorldPosition)};
        const float3 Reflected = {reflect(-ViewDirection, Surface.mNormal)};
        float2 ReflectionUV = {float2(atan2(Reflected.y, Reflected.x) * 0.159154943f + 0.5f, acos(clamp(Reflected.z, -1.0f, 1.0f)) * 0.318309886f)};
        uint2 ReflectionSize = {uint2(0, 0)};
        ReflectionTexture.GetDimensions(ReflectionSize.x, ReflectionSize.y);

        const float PoleMargin = {0.5f / max((float)ReflectionSize.y, 1.0f)};
        ReflectionUV.y = clamp(ReflectionUV.y, PoleMargin, 1.0f - PoleMargin);
        Surface.mEmissive += ReflectionTexture.SampleLevel(MaterialSampler, ReflectionUV, 0).rgb * Surface.mReflectionTint;
        Surface.mReflectionTint = 0.0f;
    }
#endif
#endif
#endif

    return Surface;
}

#if defined(MACAW_GBUFFER)
struct FGBufferOutput {
    float4 mColor : SV_TARGET0;
    float4 mNormal : SV_TARGET1;
    float4 mSpecular : SV_TARGET2;
    float4 mEmission : SV_TARGET3;
    float4 mAmbient : SV_TARGET4;
    float4 mReflection : SV_TARGET5;
};

FGBufferOutput PixelMain(FPixelInput Input, bool IsFrontFace : SV_IsFrontFace) {
    const FSurfaceMaterial Surface = {ReadSurfaceMaterial(Input, IsFrontFace)};
    FGBufferOutput Output = {(FGBufferOutput)0};
    Output.mColor = Surface.mColor;
    Output.mNormal = float4(Surface.mNormal, SurfaceParameters.y);

#if defined(MACAW_UNLIT)
    Output.mNormal.w = -1.0f;
#elif defined(LIGHTING_MODEL_GOURAUD) && !defined(MACAW_PHYSICALLY_BASED)
    Output.mAmbient.rgb = Input.mDiffuse;
    Output.mEmission.rgb = Surface.mEmissive + Input.mSpecular * Surface.mSpecularTint + Input.mAmbient * Surface.mReflectionTint;
    Output.mReflection.rgb = Input.mAmbient * (Surface.mColor.rgb * AmbientColor.rgb + Surface.mReflectionTint);
#elif !defined(WORLD_NORMAL)
    Output.mEmission.rgb = Surface.mEmissive;

#if defined(MACAW_PHYSICALLY_BASED)
    Output.mNormal.w = EncodeGBufferRoughness(Surface.mRoughness);
    Output.mSpecular = float4(Surface.mSpecularTint, GBufferPixelLightingFlag);
    Output.mAmbient.rgb = AmbientColor.rgb * Surface.mOcclusion;
    Output.mReflection.r = 1.0f - Surface.mMetallic;
#else
    Output.mSpecular.rgb = Surface.mSpecularTint * SurfaceParameters.x;
    Output.mAmbient.rgb = AmbientColor.rgb;
    Output.mReflection.rgb = Surface.mReflectionTint;
#endif

#if defined(MACAW_MATERIAL_GRAPH_NORMAL)
    Output.mSpecular.w += GBufferPixelLightingFlag;
#endif

#if defined(MACAW_RECEIVE_SHADOWS)
    Output.mSpecular.w += GBufferReceiveShadowsFlag + EncodeStaticVisibility(ReadStaticVisibility(Input.mLightmapUV));
#endif
#endif

    return Output;
}
#else
float4 PixelMain(FPixelInput Input, bool IsFrontFace : SV_IsFrontFace) : SV_TARGET {
    const FSurfaceMaterial Surface = {ReadSurfaceMaterial(Input, IsFrontFace)};

#if defined(WORLD_NORMAL)
    return float4(Surface.mNormal * 0.5f + 0.5f, 1.0f);
#elif defined(MACAW_UNLIT)
    return Surface.mColor;
#elif defined(MACAW_PHYSICALLY_BASED)
#if defined(MACAW_RECEIVE_SHADOWS)
    const FLighting Total = {AccumulatePixelLighting(Input.mPosition.xy, Input.mWorldPosition, Surface.mNormal, AmbientColor.rgb * Surface.mOcclusion, float2(1.0f, 0.0f), true, -1.0f, ReadStaticVisibility(Input.mLightmapUV), Surface.mRoughness, Surface.mSpecularTint)};
#else
    const FLighting Total = {AccumulatePixelLighting(Input.mPosition.xy, Input.mWorldPosition, Surface.mNormal, AmbientColor.rgb * Surface.mOcclusion, float2(1.0f, 0.0f), false, -1.0f, -1.0f, Surface.mRoughness, Surface.mSpecularTint)};
#endif

    return float4(Surface.mColor.rgb * (1.0f - Surface.mMetallic) * Total.mDiffuse + Total.mSpecular + Surface.mEmissive, Surface.mColor.a);
#else
#if defined(LIGHTING_MODEL_GOURAUD)
    const FLighting Total = {Input.mDiffuse, Input.mSpecular, Input.mAmbient};
#else
#if defined(MACAW_RECEIVE_SHADOWS)
    const FLighting Total = {AccumulatePixelLighting(Input.mPosition.xy, Input.mWorldPosition, Surface.mNormal, AmbientColor.rgb, SurfaceParameters.xy, true, -1.0f, ReadStaticVisibility(Input.mLightmapUV))};
#else
    const FLighting Total = {AccumulatePixelLighting(Input.mPosition.xy, Input.mWorldPosition, Surface.mNormal, AmbientColor.rgb, SurfaceParameters.xy, false)};
#endif
#endif

    const float3 Color = {Surface.mColor.rgb * Total.mDiffuse + Total.mSpecular * Surface.mSpecularTint + Surface.mEmissive + Total.mAmbient * Surface.mReflectionTint};

    return float4(Color, Surface.mColor.a);
#endif
}
#endif
