#include "LightingCommon.hlsli"

float4 WesternSkyWaterMain(FPixelInput Input) : SV_TARGET {
    const float2 Local = Input.mUV * 2.0f - 1.0f;
    const float Distance = length(Local);
    const float Angle = atan2(Local.y, Local.x);
    const float Shore = 0.86f + 0.06f * sin(Angle * 2.0f + 0.4f) + 0.05f * cos(Angle * 3.0f) + 0.03f * sin(Angle * 5.0f);
    const float Edge = 1.0f - smoothstep(Shore - 0.14f, Shore, Distance);
    clip(Edge - 0.001f);

    const float3 Position = Input.mWorldPosition;
    const float3 View = normalize(CameraAndLightCount.xyz - Position);
    const float WaveX = sin(Position.y * 5.5f + Position.x * 3.1f) + 0.45f * sin(Position.x * 11.0f - Position.y * 8.0f);
    const float WaveY = cos(Position.x * 4.8f - Position.y * 2.9f) + 0.45f * cos(Position.y * 10.5f + Position.x * 7.5f);
    const float3 Normal = normalize(float3(WaveX, WaveY, 72.0f));
    const float3 Direction = reflect(-View, Normal);
    const float Fresnel = 0.04f + 0.96f * pow(1.0f - saturate(dot(View, Normal)), 5.0f);
    const float3 Sky = lerp(float3(0.50f, 0.56f, 0.59f), float3(0.18f, 0.36f, 0.52f), saturate(Direction.z));

    const float CenterDepth = 1.0f - smoothstep(0.10f, Shore, Distance);
    const float3 ShallowTint = lerp(BaseColor.rgb, float3(0.16f, 0.28f, 0.28f), 0.55f);
    const float3 DeepTint = float3(0.05f, 0.17f, 0.23f);
    const float3 WaterTint = lerp(ShallowTint, DeepTint, CenterDepth);
    const float3 Color = lerp(WaterTint, Sky, 0.22f + Fresnel * 0.68f);
    const float Alpha = Edge * lerp(0.58f, 0.92f, CenterDepth) * BaseColor.a;
    return float4(Color, Alpha);
}

float4 WaterRippleMain(FPixelInput Input) : SV_TARGET {
    const float Radius = length(Input.mUV * 2.0f - 1.0f);
    const float Width = max(fwidth(Radius), 0.022f);
    const float OuterRing = 1.0f - smoothstep(Width, Width * 2.1f, abs(Radius - 0.84f));
    const float InnerRing = 1.0f - smoothstep(Width, Width * 2.1f, abs(Radius - 0.58f));
    const float Diameter = length(ddx(Input.mWorldPosition)) / max(length(ddx(Input.mUV)), 0.000001f);
    const float Fade = 1.0f - smoothstep(0.32f, 1.25f, Diameter);
    return float4(BaseColor.rgb, saturate(BaseColor.a * Fade * (OuterRing + 0.55f * InnerRing)));
}
