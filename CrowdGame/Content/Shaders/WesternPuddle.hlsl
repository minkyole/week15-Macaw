#include "LightingCommon.hlsli"
#include "ViewConstants.hlsli"

Texture2D<float4> OpaqueColor : register(t57);
Texture2D<float> OpaqueDepth : register(t58);

float2 ScreenUV(float4 Clip) {
    return Clip.xy / Clip.w * float2(0.5f, -0.5f) + 0.5f;
}

float4 TraceReflection(float3 Position, float3 Direction, float3 Camera) {
    uint2 Size;
    OpaqueDepth.GetDimensions(Size.x, Size.y);
    if (any(Size == 0u)) return 0.0f;

    const float4 Start = mul(float4(Position, 1.0f), ViewProjection);
    const float4 Ray = mul(float4(Direction, 0.0f), ViewProjection);
    const float DepthOffset = mul(float4(Camera, 1.0f), ViewProjection).z;
    const float DepthScale = (Start.z - DepthOffset) / Start.w;
    bool WasInFront = false;

    [loop]
    for (int Step = 1; Step <= 32; ++Step) {
        const float Distance = 0.10f + 0.014f * Step * Step;
        const float4 Clip = Start + Ray * Distance;
        if (Clip.w <= 0.0f) break;
        const float2 UV = ScreenUV(Clip);
        if (any(UV <= 0.0f) || any(UV >= 1.0f)) break;
        const float SceneDepth = OpaqueDepth.Load(int3(uint2(UV * Size), 0));
        const float SceneDistance = DepthOffset / min(SceneDepth - DepthScale, -0.0000001f);
        const float BehindSurface = Clip.w - SceneDistance;
        if (WasInFront && SceneDepth < 1.0f && BehindSurface >= 0.0f && BehindSurface < 0.09f + 0.045f * Step) {
            const float2 Edge = min(UV, 1.0f - UV);
            const float Confidence = smoothstep(0.0f, 0.08f, min(Edge.x, Edge.y)) * (1.0f - smoothstep(8.0f, 14.5f, Distance));
            return float4(OpaqueColor.SampleLevel(MaterialSampler, UV, 0).rgb, Confidence);
        }
        WasInFront = BehindSurface < 0.0f || SceneDepth >= 1.0f;
    }
    return 0.0f;
}

float4 ReflectiveWaterMain(FPixelInput Input) : SV_TARGET {
    const float2 Local = Input.mUV * 2.0f - 1.0f;
    const float Dist = length(Local);
    const float Angle = atan2(Local.y, Local.x);
    const float Shore = 0.86f + 0.06f * sin(Angle * 2.0f + 0.4f) + 0.05f * cos(Angle * 3.0f) + 0.03f * sin(Angle * 5.0f);
    const float Edge = 1.0f - smoothstep(Shore - 0.14f, Shore, Dist);
    clip(Edge - 0.001f);

    const float3 Position = Input.mWorldPosition;
    const float3 Camera = CameraAndLightCount.xyz;
    const float3 View = normalize(Camera - Position);

    // Sample opaque depth under the water pixel for soft shoreline fading and lake depth tint.
    float WaterDepth = 0.25f;
    uint2 Size;
    OpaqueDepth.GetDimensions(Size.x, Size.y);
    if (all(Size > 0u)) {
        const float4 Start = mul(float4(Position, 1.0f), ViewProjection);
        if (Start.w > 0.0001f) {
            const float2 UV = ScreenUV(Start);
            if (all(UV > 0.0f) && all(UV < 1.0f)) {
                const float SceneDepth = OpaqueDepth.Load(int3(uint2(UV * Size), 0));
                if (SceneDepth < 1.0f) {
                    const float DepthOffset = mul(float4(Camera, 1.0f), ViewProjection).z;
                    const float DepthScale = (Start.z - DepthOffset) / Start.w;
                    const float SceneDistance = DepthOffset / min(SceneDepth - DepthScale, -0.0000001f);
                    WaterDepth = max(0.0f, SceneDistance - Start.w);
                }
            }
        }
    }

    const float DepthFade = smoothstep(0.0f, 0.09f, WaterDepth);
    const float CenterDepth = saturate((1.0f - smoothstep(0.10f, Shore, Dist)) * 0.65f + smoothstep(0.04f, 0.45f, WaterDepth) * 0.55f);

    const float WaveX = sin(Position.y * 5.5f + Position.x * 3.1f) + 0.45f * sin(Position.x * 11.0f - Position.y * 8.0f);
    const float WaveY = cos(Position.x * 4.8f - Position.y * 2.9f) + 0.45f * cos(Position.y * 10.5f + Position.x * 7.5f);
    const float3 Normal = normalize(float3(WaveX, WaveY, 72.0f));
    const float3 Direction = reflect(-View, Normal);
    const float Fresnel = 0.04f + 0.96f * pow(1.0f - saturate(dot(View, Normal)), 5.0f);
    const float4 Reflection = TraceReflection(Position, Direction, Camera);
    const float3 Sky = lerp(float3(0.50f, 0.56f, 0.59f), float3(0.18f, 0.36f, 0.52f), saturate(Direction.z));
    const float3 ReflectedColor = lerp(Sky, Reflection.rgb, Reflection.a);

    const float3 ShallowTint = lerp(BaseColor.rgb, float3(0.16f, 0.28f, 0.28f), 0.55f);
    const float3 DeepTint = float3(0.05f, 0.17f, 0.23f);
    const float3 WaterTint = lerp(ShallowTint, DeepTint, CenterDepth);
    const float3 Color = lerp(WaterTint, ReflectedColor, saturate(0.22f + Fresnel * 0.68f + Reflection.a * 0.38f));
    const float Alpha = Edge * DepthFade * lerp(0.58f, 0.92f, CenterDepth) * max(BaseColor.a, 0.85f);
    clip(Alpha - 0.002f);
    return float4(Color, saturate(Alpha));
}

float4 WaterRippleMain(FPixelInput Input) : SV_TARGET {
    const float Radius = length(Input.mUV * 2.0f - 1.0f);
    const float Width = max(fwidth(Radius), 0.022f);
    const float OuterRing = 1.0f - smoothstep(Width, Width * 2.1f, abs(Radius - 0.84f));
    const float InnerRing = 1.0f - smoothstep(Width, Width * 2.1f, abs(Radius - 0.58f));
    const float Diameter = length(ddx(Input.mWorldPosition)) / max(length(ddx(Input.mUV)), 0.000001f);
    const float Fade = 1.0f - smoothstep(0.32f, 1.25f, Diameter);
    return float4(BaseColor.rgb, BaseColor.a * Fade * (OuterRing + 0.55f * InnerRing));
}
