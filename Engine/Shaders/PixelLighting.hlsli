#ifndef MacawPixelLightingIncluded
#define MacawPixelLightingIncluded

#include "LightingCommon.hlsli"

#if defined(MACAW_RECEIVE_SHADOWS)
#include "ShadowSampling.hlsli"
#endif

StructuredBuffer<uint2> TileRanges : register(t3);
StructuredBuffer<uint> TileLightIndices : register(t4);

FLighting AccumulatePixelLighting(float2 Pixel, float3 Position, float3 Normal, float3 AmbientTint, float2 SpecularParameters, bool ReceiveShadows, float DirectionalShadow, float StaticVisibility, float Roughness = 0.0f, float3 Reflectance = 0.0f) {
    FLighting Total = {SceneAmbientRadiance.rgb * AmbientTint, float3(0.0f, 0.0f, 0.0f), SceneAmbientRadiance.rgb};
    const bool Tiled = {(TileDimensions.w & 0x80000000u) == 0};
    uint2 Range = {uint2(0, TileDimensions.w & 0x7fffffffu)};

    [branch]
    if (Tiled) {
        const uint2 Tile = {min((uint2)Pixel / TileDimensions.z, TileDimensions.xy - 1)};
        Range = TileRanges[Tile.y * TileDimensions.x + Tile.x];
    }

    for (uint Offset = {0}; Offset < Range.y; ++Offset) {
        uint LightIndex = {Offset};

        [branch]
        if (Tiled) {
            LightIndex = TileLightIndices[Range.x + Offset];
        }

        const FLight Light = {Lights[LightIndex]};
        const FLighting Lighting = {EvaluateLight(Light, Position, Normal, AmbientTint, SpecularParameters, Roughness, Reflectance)};
        float Visibility = {1.0f};

#if defined(MACAW_RECEIVE_SHADOWS)
        [branch]
        if (ReceiveShadows && (Light.mShadowInfo.x >= 1.0f || Light.mShadowInfo.w >= 1.0f) && (any(Lighting.mDiffuse != 0.0f) || any(Lighting.mSpecular != 0.0f))) {
            [branch]
            if (Light.mShadowInfo.w >= 1.0f) {
                Visibility = ReadStaticLocalVisibility(Light, Position, Normal);
            }
            [branch]
            if (Light.mShadowInfo.x >= 1.0f && Visibility > 0.0f) {
                const float DynamicVisibility = {DirectionalShadow >= 0.0f && uint(Light.mDirectionAndType.w) == 1 ? DirectionalShadow : ShadowVisibility(Light, Position, Normal, Pixel)};
                Visibility = min(Visibility, DynamicVisibility);
            }
        }
        if (ReceiveShadows && Light.mShadowInfo.z > 0.0f && StaticVisibility >= 0.0f) {
            Visibility = min(Visibility, StaticVisibility);
        }
#endif

        Total.mDiffuse += Lighting.mDiffuse * Visibility;
        Total.mSpecular += Lighting.mSpecular * Visibility;
        Total.mAmbient += Lighting.mAmbient;
    }

    return Total;
}

FLighting AccumulatePixelLighting(float2 Pixel, float3 Position, float3 Normal, float3 AmbientTint, float2 SpecularParameters, bool ReceiveShadows) {
    return AccumulatePixelLighting(Pixel, Position, Normal, AmbientTint, SpecularParameters, ReceiveShadows, -1.0f, -1.0f);
}

#endif
