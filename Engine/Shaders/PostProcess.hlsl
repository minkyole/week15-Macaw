/**
 * @file PostProcess.hlsl
 * @brief 장면 컬러와 깊이로 높이 안개·깊이 및 DOF 가중치 시각화·FXAA를 처리하는 셰이더입니다.
 */

/**
 * @brief FPostProcessConstants와 같은 256바이트 레이아웃으로 픽셀 셰이더 b0에 전달하는 상수입니다.
 */
cbuffer PostProcessConstants : register(b0) {
    /**
     * @brief 장치 깊이와 화면 좌표를 월드 위치로 복원하는 행 우선 역뷰투영 행렬입니다.
     */
    row_major float4x4 InverseViewProjection;

    /**
     * @brief 정사영에서 안개 광선의 시작 평면을 계산하는 행 우선 뷰 행렬입니다.
     */
    row_major float4x4 View;

    /**
     * @brief 카메라 월드 위치 XYZ와 정사영 여부 W입니다.
     */
    float4 CameraPosition;

    /**
     * @brief 출력 폭·높이 XY와 각각의 역수 ZW입니다.
     */
    float4 ScreenSize;

    /**
     * @brief 기본 산란에 사용할 안개 RGBA 색상이며 합성에는 RGB를 사용합니다.
     */
    float4 FogColor;

    /**
     * @brief 기준 밀도·높이 감쇠·기준 월드 Z·최대 불투명도입니다.
     */
    float4 FogParameters;

    /**
     * @brief 안개 시작 거리·적분 종료 거리·적용 제외 거리와 예약값입니다.
     */
    float4 FogDistances;

    /**
     * @brief X는 후처리 패스 번호(DOF 블러에서는 레이어 0 전경, 1 배경), Y는 조리개 변의 수(원형은 0), ZW는 Near·Far 블러 비활성화 여부입니다.
     */
    float4 Settings;

    /**
     * @brief 장치 깊이 복원에 사용하는 0부터 시작하는 투영 행렬 성분 P22·P32·P23·P33입니다.
     */
    float4 ProjectionDepth;

    /**
     * @brief 초점 평면 거리(m), 무한대의 착란원 반경 K(px), 전경(착란원 상한)·배경 블러의 최대 탐색 반경(px)입니다.
     */
    float4 DepthOfFieldParameters;
};

/**
 * @brief 이전 장면 또는 안개 합성 패스의 입력 RGBA 컬러입니다.
 */
Texture2D<float4> SceneColor : register(t0);

/**
 * @brief D3D 0~1 범위의 장치 깊이를 기록한 장면 깊이 텍스처입니다.
 */
Texture2D<float> SceneDepth : register(t1);

/**
 * @brief 입력 컬러와 FXAA 주변 표본에 사용하는 선형 필터·Clamp 샘플러입니다.
 */
SamplerState LinearClamp : register(s0);

/**
 * @brief 전체 화면 삼각형에서 픽셀 단계로 전달하는 클립 위치와 UV입니다.
 */
struct FVertexOutput {
    /**
     * @brief 정점 단계의 클립 위치이며 픽셀 단계에서는 화면 픽셀 좌표입니다.
     */
    float4 mPosition : SV_POSITION;

    /**
     * @brief 장면 텍스처를 읽을 화면 UV이며 보이는 영역에서는 0~1 범위입니다.
     */
    float2 mUV : TEXCOORD0;
};

/**
 * @brief 정점 버퍼 없이 화면을 덮는 큰 삼각형과 대응 UV를 생성합니다.
 * @param[in] VertexId Draw(3, 0)에서 전달하는 0~2 정점 번호입니다.
 * @return 래스터라이저에 전달할 클립 위치와 UV입니다.
 */
FVertexOutput VertexMain(uint VertexId : SV_VertexID) {
    FVertexOutput Output = {(FVertexOutput)0};
    Output.mUV = float2((VertexId << 1) & 2, VertexId & 2);
    Output.mPosition = float4(Output.mUV * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);

    return Output;
}

/**
 * @brief 화면 UV와 장치 깊이를 역뷰투영한 뒤 동차 나눗셈으로 월드 위치를 복원합니다.
 * @param[in] UV 위쪽이 0인 장면 텍스처 좌표입니다.
 * @param[in] Depth D3D 0~1 범위의 장치 깊이입니다.
 * @return 해당 픽셀의 월드 공간 위치입니다.
 */
float3 ReconstructWorld(float2 UV, float Depth) {
    float4 World = {mul(float4(UV * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), Depth, 1.0f), InverseViewProjection)};

    return World.xyz / World.w;
}

/** @brief 장치 깊이를 원근·정사영 투영 전의 뷰 공간 Z로 복원합니다. */
float ReconstructViewDepth(float Depth) {
    // Depth = ClipZ / ClipW 관계를 투영 전 ViewZ에 대해 풉니다.
    return (ProjectionDepth.y - Depth * ProjectionDepth.w) / (Depth * ProjectionDepth.z - ProjectionDepth.x);
}

/**
 * @brief 얇은 렌즈 모델로 착란원 반경(px)을 계산합니다.
 * @param[in] ViewDepth 픽셀의 뷰 공간 깊이(m)입니다.
 * @param[in] FocusDistance 초점 평면까지의 거리(m)입니다.
 * @param[in] InfinityRadius 무한대 거리에서의 착란원 반경(px)입니다.
 * @return K · |d − S| / d이며 초점 평면에서 0, 무한대에서 K, 카메라에 가까울수록 커집니다.
 */
float ComputeCircleOfConfusionRadius(float ViewDepth, float FocusDistance, float InfinityRadius) {
    return InfinityRadius * abs(ViewDepth - FocusDistance) / max(ViewDepth, 0.0001f);
}

/**
 * @brief 착란원 반경이 이 값(px) 이하이면 선명한 픽셀로 봅니다. 그 위 1px 구간에서 흐린 레이어로 넘어갑니다.
 */
static const float DepthOfFieldSharpRadius = {0.5f};

/**
 * @brief X에 전경 가중치, Y에 배경 가중치를 반환합니다.
 * @details 흐림의 크기는 블러가 픽셀별 착란원 반경으로 표현하므로, 가중치는 원본과 흐린 레이어 사이의 전환만 담당합니다.
 * @param[in] ViewDepth 픽셀의 뷰 공간 깊이(m)입니다.
 * @param[in] Radius 픽셀의 착란원 반경(px)입니다.
 * @param[in] FocusDistance 초점 평면 거리(m)입니다.
 */
float2 ComputeDepthOfFieldWeights(float ViewDepth, float Radius, float FocusDistance) {
    const float Weight = {saturate(Radius - DepthOfFieldSharpRadius)};

    return ViewDepth < FocusDistance ? float2(Weight, 0.0f) : float2(0.0f, Weight);
}

/** @brief 착란원 반경을 직접 계산해 레이어 가중치를 반환합니다. */
float2 ComputeDepthOfFieldWeights(float ViewDepth, float4 Parameters) {
    return ComputeDepthOfFieldWeights(ViewDepth, ComputeCircleOfConfusionRadius(ViewDepth, Parameters.x, Parameters.y), Parameters.x);
}

/**
 * @brief 광선 구간의 지수 높이 밀도를 적분하여 투과율과 기본 산란 색상을 장면 컬러에 합성합니다.
 * @param[in] UV 현재 픽셀의 장면 텍스처 좌표입니다.
 * @param[in] Color 이전 패스에서 읽은 입력 RGBA 색상입니다.
 * @param[in] Depth 현재 픽셀의 D3D 장치 깊이입니다.
 * @return 안개를 합성한 RGB와 원본 알파이며 적용 제외 거리에서는 원본을 반환합니다.
 * @note 정사영 광선은 카메라 평면에서 시작합니다. 높이 변화가 작을 때는 적분의 급수 근사를 사용합니다.
 */
float4 ApplyFog(float2 UV, float4 Color, float Depth) {
    float3 World = {ReconstructWorld(UV, min(Depth, 0.999999f))};
    float3 Origin = {CameraPosition.xyz};

    if (CameraPosition.w > 0.5f) {
        Origin = ReconstructWorld(UV, 0.0f);
        Origin -= float3(View[0][2], View[1][2], View[2][2]) * mul(float4(Origin, 1.0f), View).z;
    }

    float3 Ray = {World - Origin};
    float Distance = {length(Ray)};

    if (Distance <= FogDistances.x || (FogDistances.z > 0.0f && Distance > FogDistances.z)) {
        return Color;
    }

    float EndDistance = {FogDistances.y > 0.0f ? min(Distance, FogDistances.y) : Distance};
    float SegmentLength = {max(EndDistance - FogDistances.x, 0.0f)};
    float DirectionZ = {Ray.z / max(Distance, 0.000001f)};
    float StartHeight = {Origin.z + DirectionZ * FogDistances.x};
    float EndHeight = {StartHeight + DirectionZ * SegmentLength};
    float LowerExponent = {clamp(-FogParameters.y * (min(StartHeight, EndHeight) - FogParameters.z), -80.0f, 40.0f)};
    float HeightDelta = {FogParameters.y * abs(EndHeight - StartHeight)};
    float Integral = {HeightDelta < 0.001f ? 1.0f - 0.5f * HeightDelta + HeightDelta * HeightDelta / 6.0f : (1.0f - exp(-HeightDelta)) / HeightDelta};
    float OpticalDepth = {FogParameters.x * exp(LowerExponent) * SegmentLength * Integral};
    float Opacity = {min(1.0f - exp(-OpticalDepth), FogParameters.w)};

    return float4(lerp(Color.rgb, FogColor.rgb, saturate(Opacity)), Color.a);
}

/**
 * @brief RGB 가중합으로 FXAA의 가장자리 판정에 사용할 휘도를 계산합니다.
 * @param[in] Color 휘도로 환산할 입력 RGB 색상입니다.
 * @return 0.299·0.587·0.114 가중치로 계산한 휘도입니다.
 */
float Luminance(float3 Color) {
    return dot(Color, float3(0.299f, 0.587f, 0.114f));
}

/**
 * @brief 대각선 이웃의 휘도로 가장자리 방향을 구해 제한된 방향 필터로 계단 현상을 완화합니다.
 * @param[in] UV 필터를 적용할 장면 텍스처 좌표입니다.
 * @return 대비가 낮으면 원본, 가장자리이면 필터 결과와 원본 알파를 반환합니다.
 */
float4 ApplyFXAA(float2 UV) {
    float4 Center = {SceneColor.SampleLevel(LinearClamp, UV, 0.0f)};
    float3 NorthWest = {SceneColor.SampleLevel(LinearClamp, UV + float2(-1.0f, -1.0f) * ScreenSize.zw, 0.0f).rgb};
    float3 NorthEast = {SceneColor.SampleLevel(LinearClamp, UV + float2(1.0f, -1.0f) * ScreenSize.zw, 0.0f).rgb};
    float3 SouthWest = {SceneColor.SampleLevel(LinearClamp, UV + float2(-1.0f, 1.0f) * ScreenSize.zw, 0.0f).rgb};
    float3 SouthEast = {SceneColor.SampleLevel(LinearClamp, UV + float2(1.0f, 1.0f) * ScreenSize.zw, 0.0f).rgb};
    float LumaCenter = {Luminance(Center.rgb)};
    float LumaNorthWest = {Luminance(NorthWest)};
    float LumaNorthEast = {Luminance(NorthEast)};
    float LumaSouthWest = {Luminance(SouthWest)};
    float LumaSouthEast = {Luminance(SouthEast)};
    float LumaMinimum = {min(LumaCenter, min(min(LumaNorthWest, LumaNorthEast), min(LumaSouthWest, LumaSouthEast)))};
    float LumaMaximum = {max(LumaCenter, max(max(LumaNorthWest, LumaNorthEast), max(LumaSouthWest, LumaSouthEast)))};

    if (LumaMaximum - LumaMinimum < max(0.0312f, LumaMaximum * 0.125f)) {
        return Center;
    }

    float2 Direction = {float2(-((LumaNorthWest + LumaNorthEast) - (LumaSouthWest + LumaSouthEast)), (LumaNorthWest + LumaSouthWest) - (LumaNorthEast + LumaSouthEast))};
    float Reduction = {max((LumaNorthWest + LumaNorthEast + LumaSouthWest + LumaSouthEast) * (0.25f * 0.125f), 1.0f / 128.0f)};
    float Reciprocal = {rcp(min(abs(Direction.x), abs(Direction.y)) + Reduction)};
    Direction = clamp(Direction * Reciprocal, -8.0f, 8.0f) * ScreenSize.zw;
    float3 First = {0.5f * (SceneColor.SampleLevel(LinearClamp, UV + Direction * (-1.0f / 6.0f), 0.0f).rgb + SceneColor.SampleLevel(LinearClamp, UV + Direction * (1.0f / 6.0f), 0.0f).rgb)};
    float3 Second = {First * 0.5f + 0.25f * (SceneColor.SampleLevel(LinearClamp, UV + Direction * -0.5f, 0.0f).rgb + SceneColor.SampleLevel(LinearClamp, UV + Direction * 0.5f, 0.0f).rgb)};
    float LumaSecond = {Luminance(Second)};

    return float4(LumaSecond < LumaMinimum || LumaSecond > LumaMaximum ? First : Second, Center.a);
}

/**
 * @brief 선형 색을 sRGB 전달 함수로 인코딩합니다. 조명을 선형 공간에서 계산한 값을 화면에 보여 줄 때 씁니다.
 * @param[in] Color 선형 RGB입니다.
 * @return 0~1로 제한한 sRGB 인코딩 RGB입니다.
 */
float3 LinearToSRGB(float3 Color) {
    float3 Clamped = {saturate(Color)};
    float3 Low = {Clamped * 12.92f};
    float3 High = {1.055f * pow(Clamped, 1.0f / 2.4f) - 0.055f};

    return lerp(High, Low, step(Clamped, 0.0031308f));
}

/**
 * @brief Settings.x에 따라 컬러 복사·안개 합성·깊이 또는 DOF 가중치 시각화·FXAA를 실행합니다.
 * Settings.y가 1이면 최종 출력(복사, FXAA)에 sRGB 인코딩을 적용합니다. 안개 패스는 중간 결과이므로 선형으로 둡니다.
 * @param[in] Input 화면 픽셀 위치와 보간된 장면 UV입니다.
 * @return 최종 출력 타깃에 기록할 RGBA 색상입니다.
 * @note 깊이 시각화는 뷰 공간 Z에 1-exp(-Z*0.01)을 적용하며 깊이 1의 빈 배경은 흰색입니다.
 */
float4 PixelMain(FVertexOutput Input) : SV_TARGET {
    float4 Color = {SceneColor.SampleLevel(LinearClamp, Input.mUV, 0.0f)};
    float Depth = {SceneDepth.Load(int3(int2(Input.mPosition.xy), 0))};

    if (Settings.x == 1.0f) {
        return ApplyFog(Input.mUV, Color, Depth);
    }

    if (Settings.x == 2.0f) {
        float ViewDepth = {max(ReconstructViewDepth(Depth), 0.0f)};
        float Value = {Depth >= 1.0f ? 1.0f : 1.0f - exp(-ViewDepth * 0.01f)};

        return float4(Value, Value, Value, 1.0f);
    }

    if (Settings.x == 3.0f) {
        float4 Antialiased = {ApplyFXAA(Input.mUV)};

        Color = Antialiased;
    }

    if (Settings.x == 4.0f) {
        if (Depth >= 1.0f) {
            return float4(0.0f, 0.0f, 0.0f, 1.0f);
        }

        float ViewDepth = {ReconstructViewDepth(Depth)};
        float2 Weights = {ComputeDepthOfFieldWeights(ViewDepth, DepthOfFieldParameters)};
        const float2 EnabledWeights = {Weights * (1.0f - Settings.zw)};

        return float4(EnabledWeights.x, 1.0f - max(Weights.x, Weights.y), EnabledWeights.y, 1.0f);
    }

	// 월드 좌표를 격자 셀로 투영해 셀별 고유 색상과 경계선을 합성
	if (Settings.x == 5.0f) {
		if (Depth >= 1.0f) {
			return float4(0.065f, 0.078f, 0.10f, 1.0f);
		}

		float3 WorldPos = {ReconstructWorld(Input.mUV, Depth)};
		float CellSize = {max(FogParameters.z, 4.0f)};
		float2 LocalXY = {(WorldPos.xy - FogParameters.xy) / CellSize};
		int2 Cell = {int2(floor(LocalXY))};

		uint Hash = {((uint)Cell.x * 73856093u) ^ ((uint)Cell.y * 19349663u)};
		Hash = (Hash ^ (Hash >> 13)) * 1274126177u;
		float Hue = {frac((float)(Hash & 0xFFFFu) / 65535.0f)};
		float Sat = {0.62f + 0.25f * frac((float)((Hash >> 16) & 0xFFu) / 255.0f)};
		float Val = {0.78f + 0.18f * frac((float)((Hash >> 24) & 0xFFu) / 255.0f)};
		float3 K = {float3(1.0f, 2.0f / 3.0f, 1.0f / 3.0f)};
		float3 P = {abs(frac(Hue.xxx + K.xyz) * 6.0f - 3.0f)};
		float3 CellColor = {Val * lerp(K.xxx, saturate(P - K.xxx), Sat)};

		float2 CellFrac = {frac(LocalXY)};
		float2 EdgeDist = {min(CellFrac, 1.0f - CellFrac) * CellSize};
		float BorderWidth = {max(CellSize * 0.012f, 0.35f)};
		float BorderMask = {1.0f - smoothstep(0.0f, BorderWidth, min(EdgeDist.x, EdgeDist.y))};

		float Shade = {saturate(Luminance(LinearToSRGB(Color.rgb)) * 0.85f + 0.30f)};
		float3 Tinted = {CellColor * Shade};
		float3 FinalColor = {lerp(Tinted, float3(0.04f, 0.04f, 0.06f), BorderMask * 0.85f)};

		return float4(FinalColor, 1.0f);
	}

    if (Settings.y == 1.0f) {
        return float4(LinearToSRGB(Settings.z == 1.0f ? Color.rgb : pow(saturate(Color.rgb), Settings.z)), Color.a);
    }

    return Color;
}
