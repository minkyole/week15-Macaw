#ifndef MacawRectLightingIncluded
#define MacawRectLightingIncluded

float GetRectIrradiance(float3 Center, float3 Right, float3 Up, float2 Lower, float2 Upper, float3 Normal) {
    const float3 Corners[4] = {
        Center + Right * Lower.x + Up * Lower.y,
        Center + Right * Lower.x + Up * Upper.y,
        Center + Right * Upper.x + Up * Upper.y,
        Center + Right * Upper.x + Up * Lower.y
    };
    float3 Polygon[6] = {(float3)0, (float3)0, (float3)0, (float3)0, (float3)0, (float3)0};
    uint Count = {0};
    float3 Previous = {Corners[3]};
    float PreviousFacing = {dot(Normal, Previous)};

    [unroll]
    for (uint Index = {0}; Index < 4; ++Index) {
        const float3 Corner = {Corners[Index]};
        const float Facing = {dot(Normal, Corner)};

        if ((Facing >= 0.0f) != (PreviousFacing >= 0.0f)) {
            Polygon[Count++] = lerp(Previous, Corner, PreviousFacing / (PreviousFacing - Facing));
        }
        if (Facing >= 0.0f) {
            Polygon[Count++] = Corner;
        }

        Previous = Corner;
        PreviousFacing = Facing;
    }

    if (Count < 3) {
        return 0.0f;
    }

    float3 Integral = {0.0f, 0.0f, 0.0f};
    Previous = SafeNormal(Polygon[Count - 1]);

    [loop]
    for (uint EdgeIndex = {0}; EdgeIndex < Count; ++EdgeIndex) {
        const float3 Direction = {SafeNormal(Polygon[EdgeIndex])};
        const float3 Edge = {cross(Previous, Direction)};
        const float Sine = {length(Edge)};
        const float ArcScale = {Sine > 0.000001f ? atan2(Sine, dot(Previous, Direction)) / Sine : 1.0f};
        Integral += Edge * ArcScale;
        Previous = Direction;
    }

    return max(0.0f, dot(Normal, Integral) * 0.5f);
}

FLighting EvaluateRectLight(FLight Light, float3 Position, float3 Normal, float2 SpecularParameters, float3 Intensity) {
    FLighting Result = {(FLighting)0};
    const float3 Center = {Light.mPositionAndRadius.xyz - Position};
    const float3 Forward = {Light.mDirectionAndType.xyz};
    const float Front = {dot(Forward, -Center)};
    const float Radius = {Light.mPositionAndRadius.w};
    const float DistanceRatioSquared = {dot(Center / Radius, Center / Radius)};

    if (Front <= 0.0f || DistanceRatioSquared >= 1.0f) {
        return Result;
    }

    const float3 Right = {Light.mRectRightAndHalfWidth.xyz};
    const float3 Up = {cross(Forward, Right)};
    const float2 HalfSize = {float2(Light.mRectRightAndHalfWidth.w, Light.mRectHalfHeightBarnAndSpecular.x)};
    const float BarnDepth = {Light.mRectHalfHeightBarnAndSpecular.y};
    const float BarnExtent = {Light.mRectHalfHeightBarnAndSpecular.z};
    float2 Lower = {-HalfSize};
    float2 Upper = {HalfSize};

    if (BarnDepth > 0.00001f) {
        const float2 Receiver = {float2(dot(-Center, Right), dot(-Center, Up))};
        const float ToBarnEdge = {BarnDepth / Front};

        if (ToBarnEdge >= 1.0f) {
            if (any(abs(Receiver) > HalfSize + BarnExtent / ToBarnEdge)) {
                return Result;
            }
        } else {
            const float2 Aperture = {HalfSize + BarnExtent};
            const float2 Offset = {Receiver * ToBarnEdge};
            Lower = max(Lower, (-Aperture - Offset) / (1.0f - ToBarnEdge));
            Upper = min(Upper, (Aperture - Offset) / (1.0f - ToBarnEdge));
            if (any(Upper <= Lower)) {
                return Result;
            }
        }
    }

    const float Falloff = {1.0f - DistanceRatioSquared * DistanceRatioSquared};
    const float3 Radiance = {Intensity * (Falloff * Falloff / (4.0f * HalfSize.x * HalfSize.y))};
    Result.mDiffuse = Radiance * GetRectIrradiance(Center, Right, Up, Lower, Upper, Normal);

#if defined(LIGHTING_MODEL_PHONG) || defined(LIGHTING_MODEL_GOURAUD)
    const float SpecularScale = {Light.mRectHalfHeightBarnAndSpecular.w * SpecularParameters.x};
    if (SpecularScale > 0.0f && any(Result.mDiffuse > 0.0f)) {
        const float4 Nodes = {0.069431845f, 0.330009478f, 0.669990522f, 0.930568155f};
        const float4 Weights = {0.173927423f, 0.326072577f, 0.326072577f, 0.173927423f};
        const float3 View = {SafeNormal(CameraAndLightCount.xyz - Position)};
        const float2 Size = {Upper - Lower};
        float Specular = {0.0f};

        [loop]
        for (uint Row = {0}; Row < 4; ++Row) {
            [unroll]
            for (uint Column = {0}; Column < 4; ++Column) {
                const float2 Offset = {Lower + Size * float2(Nodes[Column], Nodes[Row])};
                const float3 SampleOffset = {Center + Right * Offset.x + Up * Offset.y};
                const float InverseDistance = {rsqrt(max(dot(SampleOffset, SampleOffset), 0.00000001f))};
                const float3 Direction = {SampleOffset * InverseDistance};
                const float3 HalfVector = {SafeNormal(View + Direction)};
                const float Lobe = {dot(Normal, Direction) > 0.0f ? pow(saturate(dot(Normal, HalfVector)), SpecularParameters.y) : 0.0f};
                Specular += Weights[Column] * Weights[Row] * Lobe * Front * InverseDistance * InverseDistance * InverseDistance;
            }
        }

        Result.mSpecular = Radiance * (Specular * SpecularScale * Size.x * Size.y);
    }
#endif

    return Result;
}

#endif
