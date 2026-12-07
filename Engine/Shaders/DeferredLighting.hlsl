#define LIGHTING_MODEL_PHONG 1
#define MACAW_RECEIVE_SHADOWS 1
#include "PixelLighting.hlsli"

cbuffer DeferredConstants : register(b0) {
    row_major float4x4 InverseCameraRelativeViewProjection;
    float2 InverseSize;
    uint ViewMode;
    uint DirectionalShadowCount;
    float3 DirectionalShadowDirection;
    uint DirectionalShadowStart;
    float4 ViewOrigin;
    row_major float4x4 CameraRelativeView;
    float4 ProjectionDepth;
    float4 AmbientOcclusionProjection;
};

Texture2D<float4> SurfaceColor : register(t11);
Texture2D<float4> SurfaceNormal : register(t12);
Texture2D<float4> SurfaceSpecular : register(t13);
Texture2D<float4> SurfaceEmission : register(t14);
Texture2D<float4> SurfaceAmbient : register(t15);
Texture2D<float4> SurfaceReflection : register(t16);
Texture2D<float> SceneDepth : register(t17);
Texture2D<uint2> SceneStencil : register(t18);
Texture2D<float> DirectionalShadowMask : register(t19);
Texture2D<uint2> AmbientOcclusionMask : register(t20);

static const uint ReceivesDecalsStencil = {1};
static const uint SurfaceStencil = {2};
static const uint PrelitStencil = {4};
static const uint GouraudView = {2};
static const uint LambertView = {3};
static const uint UnlitView = {4};
static const uint WorldNormalView = {5};
static const uint BaseColorView = {7};
static const uint SpecularView = {8};
static const uint EmissiveView = {9};
static const uint AmbientColorView = {10};
static const uint ReflectionView = {11};
static const uint BaseColorAlphaView = {12};
static const uint ShininessView = {13};
static const uint ReceiveShadowsView = {14};
static const uint SceneStencilView = {16};
static const uint AmbientOcclusionView = {20};

static const float AmbientOcclusionRadius = {0.75f};
static const float AmbientOcclusionBias = {0.02f};
static const float2 AmbientOcclusionSamples[12] = {
    float2(0.30f, 0.0f),
    float2(0.0f, 0.30f),
    float2(-0.30f, 0.0f),
    float2(0.0f, -0.30f),
    float2(0.60f, 0.25f),
    float2(0.32f, 0.77f),
    float2(-0.25f, 0.60f),
    float2(-0.77f, 0.32f),
    float2(-0.60f, -0.25f),
    float2(-0.32f, -0.77f),
    float2(0.25f, -0.60f),
    float2(0.77f, -0.32f)
};

float4 VertexMain(uint VertexId : SV_VertexID) : SV_POSITION {
    const float2 UV = {float2((VertexId << 1) & 2, VertexId & 2)};

    return float4(UV * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
}

float3 ReconstructWorld(float2 Ndc, float Depth) {
    const float4 Relative = {mul(float4(Ndc, Depth, 1.0f), InverseCameraRelativeViewProjection)};

    return Relative.xyz / Relative.w + ViewOrigin.xyz;
}

float3 VisualizeMaterialBuffer(int3 Texel) {
    switch (ViewMode) {
    case BaseColorView:
        return SurfaceColor.Load(Texel).rgb;
    case SpecularView:
        return SurfaceSpecular.Load(Texel).rgb;
    case EmissiveView:
        return SurfaceEmission.Load(Texel).rgb;
    case AmbientColorView:
        return SurfaceAmbient.Load(Texel).rgb;
    case ReflectionView:
        return SurfaceReflection.Load(Texel).rgb;
    case BaseColorAlphaView:
        return SurfaceColor.Load(Texel).a;
    case ShininessView: {
        const float Surface = {SurfaceNormal.Load(Texel).w};
        return Surface > 0.0f && Surface <= 0.5f ? 1.0f - DecodeGBufferRoughness(Surface) : log2(max(Surface, 1.0f)) / 10.0f;
    }
    case ReceiveShadowsView:
        return HasGBufferFlag(SurfaceSpecular.Load(Texel).w, GBufferReceiveShadowsFlag);
    default:
        return 0.0f;
    }
}

float DirectionalShadowProjection(float4 Pixel : SV_POSITION) : SV_TARGET {
    const int3 Texel = {int3(int2(Pixel.xy), 0)};
    const uint Stencil = {SceneStencil.Load(Texel).g};

    if ((Stencil & SurfaceStencil) == 0 || (Stencil & PrelitStencil) != 0 || !HasGBufferFlag(SurfaceSpecular.Load(Texel).w, GBufferReceiveShadowsFlag)) {
        return 1.0f;
    }

    const float4 NormalData = {SurfaceNormal.Load(Texel)};
    const float3 Normal = {SafeNormal(NormalData.xyz)};
    if (NormalData.w < 0.0f || dot(Normal, -DirectionalShadowDirection) <= 0.0f) {
        return 1.0f;
    }

    const float2 Ndc = {Pixel.xy * InverseSize * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f)};
    const float3 Position = {ReconstructWorld(Ndc, SceneDepth.Load(Texel))};
    return DirectionalShadowVisibility(DirectionalShadowStart, DirectionalShadowCount, DirectionalShadowDirection, Position, Normal, Pixel.xy);
}

float LinearViewDepth(float Depth) {
    return (ProjectionDepth.y - Depth * ProjectionDepth.w) / (Depth * ProjectionDepth.z - ProjectionDepth.x);
}

float3 ReconstructViewPosition(int2 Texel, float Depth) {
    const float2 Ndc = {(float2(Texel) + 0.5f) * InverseSize * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f)};
    const float ClipW = {Depth * ProjectionDepth.z + ProjectionDepth.w};

    return float3(Ndc * ClipW / AmbientOcclusionProjection.xy, Depth);
}

uint PackAmbientOcclusion(float3 Normal, float Visibility) {
    const uint4 Packed = {uint4(round(saturate(float4(Normal * 0.5f + 0.5f, Visibility)) * 255.0f))};

    return Packed.x | (Packed.y << 8) | (Packed.z << 16) | (Packed.w << 24);
}

uint2 AmbientOcclusionMain(float4 Pixel : SV_POSITION) : SV_TARGET {
    uint Width = {0};
    uint Height = {0};
    SceneDepth.GetDimensions(Width, Height);
    const int2 Size = {int2(Width, Height)};
    const int2 CenterTexel = {min(int2(Pixel.xy) * 2 + 1, Size - 1)};
    const int3 Center = {int3(CenterTexel, 0)};
    const uint Stencil = {SceneStencil.Load(Center).g};

    if ((Stencil & (SurfaceStencil | PrelitStencil)) != SurfaceStencil) {
        return uint2(0, 0);
    }

    const float4 NormalData = {SurfaceNormal.Load(Center)};
    const float DeviceDepth = {SceneDepth.Load(Center)};

    if (NormalData.w < 0.0f || DeviceDepth >= 1.0f) {
        return uint2(0, 0);
    }

    const float Depth = {LinearViewDepth(DeviceDepth)};
    const float3 WorldNormal = {SafeNormal(NormalData.xyz)};
    const float ClipW = {Depth * ProjectionDepth.z + ProjectionDepth.w};
    float2 Radius = {AmbientOcclusionRadius * AmbientOcclusionProjection.xy * 0.5f / (InverseSize * ClipW)};
    const float MaxRadius = {max(Radius.x, Radius.y)};
    const float Coverage = {smoothstep(2.0f, 5.0f, MaxRadius)};

    if (Coverage <= 0.0f) {
        return uint2(asuint(Depth), PackAmbientOcclusion(WorldNormal, 1.0f));
    }

    Radius *= min(1.0f, 48.0f / MaxRadius);
    const float3 Position = {ReconstructViewPosition(CenterTexel, Depth)};
    const float3 Normal = {mul(WorldNormal, (float3x3)CameraRelativeView)};
    const float Angle = {6.28318531f * frac(52.9829189f * frac(dot(floor(Pixel.xy), float2(0.06711056f, 0.00583715f))))};
    float SinAngle = {0.0f};
    float CosAngle = {0.0f};
    sincos(Angle, SinAngle, CosAngle);

    float Occlusion = {0.0f};

    [unroll]
    for (uint Index = {0}; Index < 12; ++Index) {
        const float2 Sample = {AmbientOcclusionSamples[Index]};
        const float2 Offset = {float2(Sample.x * CosAngle - Sample.y * SinAngle, Sample.x * SinAngle + Sample.y * CosAngle)};
        const int2 SampleTexel = {CenterTexel + int2(round(Offset * Radius))};

        if (any(SampleTexel < 0) || any(SampleTexel >= Size)) {
            continue;
        }

        const float SampleDepth = {SceneDepth.Load(int3(SampleTexel, 0))};

        if (SampleDepth >= 1.0f) {
            continue;
        }

        const float3 Delta = {ReconstructViewPosition(SampleTexel, LinearViewDepth(SampleDepth)) - Position};
        const float DistanceSquared = {dot(Delta, Delta)};
        const float Elevation = {saturate((dot(Normal, Delta) - AmbientOcclusionBias) * rsqrt(max(DistanceSquared, 0.000001f)))};
        const float Falloff = {saturate(1.0f - DistanceSquared / (AmbientOcclusionRadius * AmbientOcclusionRadius))};
        Occlusion += Elevation * Falloff;
    }

    const float Visibility = {1.0f - saturate(Occlusion * Coverage * (3.0f / 12.0f))};

    return uint2(asuint(Depth), PackAmbientOcclusion(WorldNormal, Visibility));
}

float UpsampleAmbientOcclusion(float2 Pixel, float Depth, float3 Normal) {
    uint Width = {0};
    uint Height = {0};
    AmbientOcclusionMask.GetDimensions(Width, Height);
    const int2 Last = {int2(Width, Height) - 1};
    const float ViewDepth = {LinearViewDepth(Depth)};
    const float2 Coordinate = {Pixel * 0.5f - 0.5f};
    const int2 Base = {int2(floor(Coordinate))};
    const float2 Fraction = {frac(Coordinate)};
    float Occlusion = {0.0f};
    float WeightSum = {0.0f};

    [unroll]
    for (uint Index = {0}; Index < 4; ++Index) {
        const int2 Offset = {int2(Index & 1, Index >> 1)};
        const uint2 Guide = {AmbientOcclusionMask.Load(int3(clamp(Base + Offset, int2(0, 0), Last), 0))};
        const float GuideDepth = {asfloat(Guide.x)};
        const float3 GuideNormal = {float3(Guide.y & 255, (Guide.y >> 8) & 255, (Guide.y >> 16) & 255) * (2.0f / 255.0f) - 1.0f};
        const float DepthWeight = {GuideDepth > 0.0f ? saturate(1.0f - abs(ViewDepth - GuideDepth) / (AmbientOcclusionRadius * 0.25f)) : 0.0f};
        const float NormalWeight = {saturate((dot(Normal, GuideNormal) - 0.70f) / 0.30f)};
        const float2 SpatialWeight = {lerp(1.0f - Fraction, Fraction, float2(Offset))};
        const float Weight = {DepthWeight * NormalWeight * SpatialWeight.x * SpatialWeight.y};
        Occlusion += (255.0f - float(Guide.y >> 24)) * (Weight / 255.0f);
        WeightSum += Weight;
    }

    return 1.0f - Occlusion / max(WeightSum, 0.0001f);
}

float ReadAmbientOcclusion(float2 Pixel, float Depth, float3 Normal) {
    float Visibility = {1.0f};

    [branch]
    if (AmbientOcclusionProjection.z != 0.0f && Depth < 1.0f) {
        Visibility = UpsampleAmbientOcclusion(Pixel, Depth, Normal);
    }

    return Visibility;
}

float4 PixelMain(float4 Pixel : SV_POSITION) : SV_TARGET {
    const int3 Texel = {int3(int2(Pixel.xy), 0)};
    const uint Stencil = {SceneStencil.Load(Texel).g};

    if (ViewMode == SceneStencilView) {
        return float4((Stencil & ReceivesDecalsStencil) != 0, (Stencil & SurfaceStencil) != 0, (Stencil & PrelitStencil) != 0, 1.0f);
    }

    if (ViewMode == AmbientOcclusionView) {
        float Visibility = {1.0f};

        if ((Stencil & (SurfaceStencil | PrelitStencil)) == SurfaceStencil) {
            const float4 NormalData = {SurfaceNormal.Load(Texel)};

            if (NormalData.w >= 0.0f) {
                Visibility = ReadAmbientOcclusion(Pixel.xy, SceneDepth.Load(Texel), SafeNormal(NormalData.xyz));
            }
        }

        return float4(Visibility.xxx, 1.0f);
    }

    if (ViewMode >= BaseColorView && ViewMode <= ReceiveShadowsView) {
        if ((Stencil & SurfaceStencil) == 0) {
            discard;
        }

        return float4(VisualizeMaterialBuffer(Texel), 1.0f);
    }

    if ((Stencil & (SurfaceStencil | PrelitStencil)) == 0) {
        discard;
    }

    const float4 Color = {SurfaceColor.Load(Texel)};

    if ((Stencil & PrelitStencil) != 0 || ViewMode == UnlitView) {
        return Color;
    }

    const float4 NormalData = {SurfaceNormal.Load(Texel)};
    const float3 Normal = {SafeNormal(NormalData.xyz)};

    if (ViewMode == WorldNormalView) {
        return float4(Normal * 0.5f + 0.5f, 1.0f);
    }

    if (NormalData.w < 0.0f) {
        return Color;
    }

    const float4 Emission = {SurfaceEmission.Load(Texel)};
    const float3 Ambient = {SurfaceAmbient.Load(Texel).rgb};
    const float4 Specular = {SurfaceSpecular.Load(Texel)};
    const float4 Reflection = {SurfaceReflection.Load(Texel)};
    const float Depth = {SceneDepth.Load(Texel)};
    const float AmbientVisibility = {ReadAmbientOcclusion(Pixel.xy, Depth, Normal)};
    const bool UsePixelLighting = {HasGBufferFlag(Specular.w, GBufferPixelLightingFlag)};

    if (ViewMode == GouraudView && !UsePixelLighting) {
        return float4(max(Color.rgb * Ambient + Emission.rgb - Reflection.rgb * (1.0f - AmbientVisibility), 0.0f), Color.a);
    }

    const float2 Ndc = {Pixel.xy * InverseSize * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f)};
    const float3 Position = {ReconstructWorld(Ndc, Depth)};
    const bool ReceiveShadows = {HasGBufferFlag(Specular.w, GBufferReceiveShadowsFlag)};
    const float2 SpecularParameters = {float2(ViewMode == LambertView ? 0.0f : 1.0f, NormalData.w)};
    const float DirectionalShadow = {DirectionalShadowCount > 0 ? DirectionalShadowMask.Load(Texel) : -1.0f};
    const float Roughness = {DecodeGBufferRoughness(NormalData.w)};
    const FLighting Total = {AccumulatePixelLighting(Pixel.xy, Position, Normal, Ambient * AmbientVisibility, SpecularParameters, ReceiveShadows, DirectionalShadow, DecodeStaticVisibility(Specular.w), Roughness, Specular.rgb)};
    if (Roughness > 0.0f) {
        return float4(Color.rgb * Reflection.r * Total.mDiffuse + Total.mSpecular + Emission.rgb, Color.a);
    }

    const float3 Lit = {Color.rgb * Total.mDiffuse + Total.mSpecular * Specular.rgb + Emission.rgb + Total.mAmbient * Reflection.rgb * AmbientVisibility};

    return float4(Lit, Color.a);
}
