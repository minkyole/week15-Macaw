/**
 * @file FShadowResources.cpp
 * @brief 광원별 그림자 맵의 아틀라스 할당·행렬과 셰이더·미리보기 자원을 관리합니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "Core/Literals/AngleFunctions.h"
#include "FShadowResources.h"

#include "FMeshPass.h"
#include "FScene.h"
#include "FScenePrimitive.h"
#include "Asset/UStaticMesh.h"
#include "Engine/FStaticLightmap.h"
#include "FViewVisibility.h"
#include "FLandscapeViewLods.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Core/GuidHash.h"
#include "Core/Stats.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>
#include <utility>

using namespace Core::Literals;

namespace Renderer {

    /**
     * @brief 그림자 내장 셰이더와 아틀라스 구성에 사용하는 내부 도우미입니다.
     */
    namespace {

        static_assert(sizeof(FGpuShadow) == 128);

        /**
         * @brief Direct3D 11에서 지원하는 그림자 아틀라스 한 변의 최대 픽셀 수입니다.
         */
        constexpr Uint32 AtlasSize{D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION};
        constexpr Uint32 CompactAtlasSize{8192};
        const Core::TStaticArray<FVector, 6> CubeDirections{{{1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}}};

        /**
         * @brief 그림자 타일의 각 가장자리에 확보하는 보호 픽셀 수입니다.
         */
        constexpr Uint32 Guard{4};

        FVector LightUp(const FVector& Direction);

        bool IsLocalShadowFaceInView(const Engine::FSceneView& View, const Engine::FLightSceneProxy& Light, const FVector& Direction, Core::FAngle FieldOfView) {
            const float Range{Light.mAttenuationRadius.GetBase()};
            const FVector Right{LightUp(Direction).Cross(Direction).Normalized()};
            const FVector Up{Direction.Cross(Right)};
            const FVector End{Light.mPosition + Direction * Range};
            const float Extent{Range * Core::Math::Tan(FieldOfView * 0.5f)};
            const Core::TStaticArray<FVector, 5> Corners{{Light.mPosition, End + (Right + Up) * Extent, End + (Right - Up) * Extent, End - (Right - Up) * Extent, End - (Right + Up) * Extent}};
            Uint32 Outside{63u};

            for (const FVector& Corner : Corners) {
                const FVector4 Clip{FVector4{Corner, 1.0f} * View.mViewProjection};
                const float Limit{Clip.w + std::abs(Clip.w) * 0.12f};
                Outside &= (Clip.x < -Limit ? 1u : 0u) | (Clip.x > Limit ? 2u : 0u) | (Clip.y < -Limit ? 4u : 0u) | (Clip.y > Limit ? 8u : 0u) | (Clip.z < 0.0f ? 16u : 0u) | (Clip.z > Clip.w ? 32u : 0u);

                if (Outside == 0) {
                    return true;
                }
            }

            return false;
        }

        Uint32 SelectLocalShadowResolution(const Engine::FSceneView& View, const Engine::FLightSceneProxy& Light, Uint32 Requested, Uint32 Previous) {
            const float Radius{Light.mAttenuationRadius.GetBase()};
            const float Distance{(View.mLocation - Light.mPosition).Length()};
            const float NearLimit{std::min(Radius * 0.65f, (7.0_m).GetBase())};
            if (Distance <= NearLimit * (Previous == Requested ? 1.15f : 1.0f)) {
                return Requested;
            }

            const float Brightness{Light.mIntensity * std::max({Light.mColor.x, Light.mColor.y, Light.mColor.z})};
            const float IntensityWeight{std::sqrt(std::clamp(Brightness, 0.125f, 1.0f))};
            const float ScreenRadius{View.mProjection(1, 1) * 0.5f * View.mSize.y * Radius / (View.mOrthographic ? 1.0f : std::max((1.0_m).GetBase(), Distance - Radius))};
            const float Importance{ScreenRadius * IntensityWeight};
            const float LargeThreshold{Previous >= 512u ? 425.0f : 500.0f};
            const float MediumThreshold{Previous >= 256u ? 85.0f : 100.0f};
            const Uint32 Limit{Importance >= LargeThreshold ? 512u : Importance >= MediumThreshold ? 256u : 128u};
            return std::min(Requested, Limit);
        }

        Index_t SelectDynamicCasterLod(const FScenePrimitive& Primitive, const Asset::UStaticMesh& Mesh, const Engine::FSceneViewFamily& Family, const FGpuShadow& Map, const FVector& LightPosition, Uint32 Resolution, Index_t Face, Index_t PreviousLod) {
            const auto& View{Family.mView};
            const FBox& Bounds{Primitive.mProxy->mBounds};
            const FVector Center{(Bounds.mMinimum + Bounds.mMaximum) * 0.5f};
            const float Radius{(Bounds.mMaximum - Bounds.mMinimum).Length() * 0.5f};
            const float Distance{std::max((Center - View.mLocation).Length() - Radius, (0.01_m).GetBase())};
            const bool MatchSurface{!View.mOrthographic && Distance < (7.0_m).GetBase()};

            const FMatrix& World{Primitive.mObjectConstants.mWorld};
            const float Scale{std::sqrt(std::max({FVector{World(0, 0), World(0, 1), World(0, 2)}.LengthSquared(), FVector{World(1, 0), World(1, 1), World(1, 2)}.LengthSquared(), FVector{World(2, 0), World(2, 1), World(2, 2)}.LengthSquared()}))};
            const float ViewProjectionScale{View.mProjection(1, 1) * 0.5f * View.mSize.y};
            const float SurfacePixelsPerUnit{ViewProjectionScale / (View.mOrthographic ? 1.0f : Distance)};
            const float SurfaceError{Asset::GetMeshLodPreset(Mesh.GetLodGroup()).mPixelError};
            const bool LocalLight{Map.mSoftness.z > 0.0f};
            const float LightDepth{LocalLight ? std::max(Map.mSoftness.z, (FVector4{Center, 1.0f} * Map.mViewProjection).w - Radius) : 1.0f};
            const float TexelsPerUnit{Map.mSoftness.y * static_cast<float>(Resolution) / LightDepth};
            float ScreenDistance{LocalLight ? Distance : std::min(Distance, std::max(Map.mCascade.x, (7.0_m).GetBase()))};
            float Magnification{1.0f};

            if (LocalLight) {
                const FVector LightToCaster{Center - LightPosition};
                const float LightDistance{std::max(LightToCaster.Length(), Map.mSoftness.z)};
                const FVector ShadowDirection{LightToCaster / LightDistance};
                const float ReceiverDepth{std::clamp((View.mLocation - LightPosition).Dot(ShadowDirection), LightDistance, std::max(LightDistance, Map.mSoftness.w))};
                Magnification = ReceiverDepth / LightDistance;
                const float ReceiverDistance{(LightPosition + ShadowDirection * ReceiverDepth - View.mLocation).Length() - Radius * Magnification};
                ScreenDistance = std::min(Distance, std::max(ReceiverDistance, (1.0_m).GetBase()));
            }

            const float PixelsPerUnit{ViewProjectionScale * Magnification / (View.mOrthographic ? 1.0f : ScreenDistance)};
            const float ScreenBudget{LocalLight ? 4.0f : Face == 0 ? 2.0f : 3.0f};
            const float TexelBudget{LocalLight ? 2.0f : Face == 0 ? 1.0f : 1.5f};
            const float ErrorScale{Scale * std::max(PixelsPerUnit / ScreenBudget, TexelsPerUnit / TexelBudget)};

            for (Index_t Lod{Mesh.GetLodCount() - 1}; Lod > 0; --Lod) {
                const float Threshold{PreviousLod != InvalidIndex && Lod > PreviousLod ? 0.8f : 1.0f};
                const float Error{Mesh.GetLodError(Lod)};
                if (Error * Scale * SurfacePixelsPerUnit <= SurfaceError || (!MatchSurface && Error * ErrorScale <= Threshold)) {
                    return Lod;
                }
            }

            return 0;
        }

        /**
         * @brief 그림자 아틀라스 미리보기 패스의 내장 HLSL 소스입니다.
         */
        constexpr char ShadowShader[]{"struct FOutput { float4 mPosition : SV_POSITION; float2 mUV : TEXCOORD0; };" "FOutput PreviewVertex(uint Index : SV_VertexID) { FOutput Output = {(FOutput)0}; Output.mUV = float2((Index << 1) & 2, Index & 2); Output.mPosition = float4(Output.mUV * float2(2, -2) + float2(-1, 1), 0, 1); return Output; }" "Texture2D<float> Atlas : register(t5);" "float4 PreviewPixel(FOutput Input) : SV_TARGET { uint Width = {0}; uint Height = {0}; Atlas.GetDimensions(Width, Height); float Depth = {Atlas.Load(int3(min(uint2(Input.mUV * float2(Width, Height)), uint2(Width - 1, Height - 1)), 0))}; float Value = {pow(saturate(Depth), 32)}; return float4(Value, Value, Value, 1); }"};

        /**
         * @brief 내장 그림자 HLSL의 지정한 진입점을 컴파일합니다.
         * @param[in] Entry 컴파일할 HLSL 진입점 이름입니다.
         * @param[in] Profile 컴파일 대상 셰이더 프로필입니다.
         * @param[out] Code 생성한 셰이더 바이트코드를 받을 COM 포인터입니다.
         * @return 셰이더 바이트코드 생성에 성공하면 true입니다.
         */
        bool CompileShadow(const char* Entry, const char* Profile, Microsoft::WRL::ComPtr<ID3DBlob>& Code) {
            Microsoft::WRL::ComPtr<ID3DBlob> Errors{};
            UINT CompileFlags{D3DCOMPILE_ENABLE_STRICTNESS};

#ifdef _DEBUG
            CompileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
            CompileFlags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

            return SUCCEEDED(D3DCompile(ShadowShader, sizeof(ShadowShader) - 1, "ShadowAtlas", nullptr, nullptr, Entry, Profile, CompileFlags, 0, Code.GetAddressOf(), Errors.GetAddressOf()));
        }

        /**
         * @brief 광원 방향과 평행하지 않은 뷰 행렬용 위쪽 축을 선택합니다.
         * @param[in] Direction 광원이 비추는 월드 공간 방향입니다.
         * @return 안정적인 LookTo() 계산에 사용할 월드 Y축 또는 Z축입니다.
         */
        FVector LightUp(const FVector& Direction) {
            return std::abs(Direction.z) > 0.95f ? FVector{0.0f, 1.0f, 0.0f} : FVector{0.0f, 0.0f, 1.0f};
        }

        /**
         * @brief 64비트 값을 고르게 섞습니다(splitmix64). 캐스터 해시를 합산할 때 서로 다른 입력이 겹치지 않게 합니다.
         */
        Uint64 MixBits(Uint64 Value) {
            Value ^= Value >> 30;
            Value *= 0xBF58476D1CE4E5B9ull;
            Value ^= Value >> 27;
            Value *= 0x94D049BB133111EBull;
            Value ^= Value >> 31;

            return Value;
        }

        /**
         * @brief 박스가 구와 겹치는지 검사합니다. 광원 영향 범위 밖의 캐스터를 거를 때 씁니다.
         */
        bool IntersectsSphere(const FBox& Bounds, const FVector& Center, float Radius) {
            const float X{std::clamp(Center.x, Bounds.mMinimum.x, Bounds.mMaximum.x) - Center.x};
            const float Y{std::clamp(Center.y, Bounds.mMinimum.y, Bounds.mMaximum.y) - Center.y};
            const float Z{std::clamp(Center.z, Bounds.mMinimum.z, Bounds.mMaximum.z) - Center.z};

            return X * X + Y * Y + Z * Z <= Radius * Radius;
        }

        /**
         * @brief 그림자 바이어스 프리셋 범위를 검증하고 잘못된 값은 기본값으로 대체합니다.
         * @param Preset 유효 범위 안의 그림자 바이어스 단계입니다.
         * @return 유효한 프리셋 단계입니다.
         */
        Engine::EShadowBiasPreset ValidBiasPreset(Engine::EShadowBiasPreset Preset) {
            return static_cast<Uint32>(Preset) < Engine::ShadowBiasPresetCount ? Preset : Engine::DefaultShadowBiasPreset;
        }

        Engine::EShadowBiasPreset QuantizeBiasPreset(float Bias, float Step) {
            if (!std::isfinite(Bias)) {
                return Engine::DefaultShadowBiasPreset;
            }

            const float MaximumLevel{static_cast<float>(Engine::ShadowBiasPresetCount - 1)};
            const float Level{std::round(std::clamp(Bias / Step, 0.0f, MaximumLevel))};

            return static_cast<Engine::EShadowBiasPreset>(Level);
        }

        Engine::EShadowBiasPreset SelectDepthBiasPreset(const Renderer::FGpuShadow& Map, Uint32 Resolution) {
            constexpr float DepthUnits{static_cast<float>((1u << 24) - 1u)};
            constexpr float MinimumOffset{(0.25_mm).GetBase()};
            constexpr float MaximumOffset{(3_mm).GetBase()};
            constexpr float ReferenceDepthFraction{0.25f};
            constexpr float TexelFraction{0.25f};
            const float NearPlane{Map.mSoftness.z};
            const float FarPlane{Map.mSoftness.w};
            const float DepthRange{FarPlane - NearPlane};
            float WorldTexelSize{1.0f / (Map.mSoftness.y * static_cast<float>(Resolution))};
            float DepthScale{1.0f / DepthRange};

            if (NearPlane > 0.0f) {
                const float ReferenceDepth{NearPlane + DepthRange * ReferenceDepthFraction};
                WorldTexelSize *= ReferenceDepth;
                DepthScale *= (NearPlane / ReferenceDepth) * (FarPlane / ReferenceDepth);
            }

            const float WorldOffset{std::clamp(WorldTexelSize * TexelFraction, MinimumOffset, MaximumOffset)};

            return QuantizeBiasPreset(WorldOffset * DepthScale * DepthUnits, static_cast<float>(Engine::ShadowDepthBiasStep));
        }

        Engine::EShadowBiasPreset SelectSlopeBiasPreset(const Renderer::FGpuShadow& Map, const RenderCore::FShadowSettings& Settings) {
            float FilterRadius{};

            if (Settings.mFilter == RenderCore::EShadowFilter::PCF) {
                FilterRadius = static_cast<float>(Settings.mPCFSize / 2);
            } else if (Settings.mFilter == RenderCore::EShadowFilter::PCSS) {
                const float RepresentativeRadius{Map.mSoftness.x > 0.0f ? 3.0f : 1.0f};
                FilterRadius = std::min(RepresentativeRadius, Settings.mPCSSMaxFilterTexels);
            }

            return QuantizeBiasPreset(0.5f + FilterRadius, Engine::ShadowSlopeBiasStep);
        }

        float GetCascadeSplit(float NearDistance, float FarDistance, float Exponent, Uint32 Split, Uint32 Count) {
            if (Split == 0) {
                return NearDistance;
            }

            if (Split == Count) {
                return FarDistance;
            }

            float Weight{1.0f};
            float Total{};
            float Accumulated{};

            for (Uint32 Index{}; Index < Count; ++Index) {
                Total += Weight;
                if (Index < Split) {
                    Accumulated += Weight;
                }

                Weight *= Exponent;
            }

            return std::lerp(NearDistance, FarDistance, Accumulated / Total);
        }

        Core::TStaticArray<FVector, 8> GetCascadeCorners(const Engine::FSceneView& View, float NearDistance, float FarDistance) {
            const FVector Right{View.mView(0, 0), View.mView(1, 0), View.mView(2, 0)};
            const FVector Up{View.mView(0, 1), View.mView(1, 1), View.mView(2, 1)};
            const FVector Forward{View.mForward.Normalized()};
            Core::TStaticArray<FVector, 8> Corners{};

            for (Index_t Index{}; Index < Corners.size(); ++Index) {
                const float Depth{Index < 4 ? NearDistance : FarDistance};
                const float Scale{View.mOrthographic ? 1.0f : Depth};
                const float XOffset{View.mOrthographic ? View.mProjection(3, 0) : View.mProjection(2, 0)};
                const float YOffset{View.mOrthographic ? View.mProjection(3, 1) : View.mProjection(2, 1)};
                const float X{((Index & 1 ? 1.0f : -1.0f) - XOffset) * Scale / View.mProjection(0, 0)};
                const float Y{((Index & 2 ? 1.0f : -1.0f) - YOffset) * Scale / View.mProjection(1, 1)};
                Corners[Index] = Forward * Depth + Right * X + Up * Y;
            }

            return Corners;
        }

        FDirectionalShadowCull MakeDirectionalCasterVolume(const Engine::FSceneView& View, const Core::TStaticArray<FVector, 8>& Corners, const FVector& Direction, float MinimumLightDepth, bool FarCascade) {
            constexpr Core::TStaticArray<Core::TStaticArray<Index_t, 3>, 6> Faces{{{0, 1, 2}, {4, 5, 6}, {0, 2, 4}, {1, 3, 5}, {0, 1, 4}, {2, 3, 6}}};
            constexpr Core::TStaticArray<Core::TStaticArray<Index_t, 2>, 12> Edges{{{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7}, {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}}};
            const FVector InteriorPoint{std::accumulate(Corners.begin(), Corners.end(), FVector{}) / static_cast<float>(Corners.size())};
            FDirectionalShadowCull Cull{};
            Cull.mOrigin = View.mLocation;
            Cull.mFarCascade = FarCascade;
            const float MinimumScreenRadius{0.01f / std::max(std::abs(View.mProjection(0, 0)), std::abs(View.mProjection(1, 1)))};
            Cull.mMinimumScreenRadiusSquared = View.mOrthographic ? 0.0f : MinimumScreenRadius * MinimumScreenRadius;

            for (const auto& Face : Faces) {
                const FVector& A{Corners[Face[0]]};
                FVector Normal{(Corners[Face[1]] - A).Cross(Corners[Face[2]] - A).Normalized()};
                if (Normal.Dot(InteriorPoint - A) < 0.0f) {
                    Normal = -Normal;
                }

                if (Normal.Dot(Direction) <= 0.0f) {
                    Cull.mPlanes[Cull.mPlaneCount++] = {Normal, -Normal.Dot(A)};
                }
            }

            for (const auto& Edge : Edges) {
                const FVector& A{Corners[Edge[0]]};
                FVector Normal{(Corners[Edge[1]] - A).Cross(Direction).Normalized()};
                if (Normal.LengthSquared() == 0.0f) {
                    continue;
                }

                if (Normal.Dot(InteriorPoint - A) < 0.0f) {
                    Normal = -Normal;
                }

                const bool Supporting{std::ranges::all_of(Corners, [&](const FVector& Corner) {
                    return Normal.Dot(Corner - A) >= -(0.001_m).GetBase();
                })};

                if (Supporting) {
                    Cull.mPlanes[Cull.mPlaneCount++] = {Normal, -Normal.Dot(A)};
                }
            }

            Cull.mPlanes[Cull.mPlaneCount++] = {Direction, -MinimumLightDepth};
            return Cull;
        }

        /**
         * @brief 이번 프레임에 이 캐스케이드를 반드시 다시 그려야 하는 차례인지 정합니다.
         * @details 0번은 매 프레임, 1번은 짝수 프레임, 2번 이후는 4프레임마다 그리되 짝·홀 번호를 1·3번째 프레임에 엇갈려 놓아
         *          한 프레임에 0번 외 캐스케이드가 하나만 그려지게 합니다.
         */
        bool IsCascadeDue(Index_t Cascade, Uint64 Frame) {
            if (Cascade == 0) {
                return true;
            }

            if (Cascade == 1) {
                return Frame % 2 == 0;
            }

            return Frame % 4 == (Cascade % 2 == 0 ? 1u : 3u);
        }

        /**
         * @brief 현재 카메라의 캐스케이드 구간(절두체 조각의 꼭짓점 8개)이 예전 투영 안에 들어가는지 검사합니다.
         * @details 가장자리는 새 투영이 남겨 두는 여백과 같은 4텍셀을 빼고 검사해 PCF 필터가 타일 밖을 읽지 않게 합니다.
         */
        bool CascadeCovers(const FMatrix& ViewProjection, const Engine::FSceneView& View, float NearDistance, float FarDistance, Uint32 Resolution) {
            constexpr float MarginTexels{4.0f};
            const float Limit{1.0f - 2.0f * MarginTexels / static_cast<float>(Resolution)};

            for (const FVector& Corner : GetCascadeCorners(View, NearDistance, FarDistance)) {
                const FVector4 Clip{FVector4{View.mLocation + Corner, 1.0f} * ViewProjection};

                if (std::abs(Clip.x) > Limit * Clip.w || std::abs(Clip.y) > Limit * Clip.w || Clip.z < 0.0f || Clip.z > Clip.w) {
                    return false;
                }
            }

            return true;
        }

        void SetupDirectionalCascade(const Engine::FSceneView& View, const Engine::FLightSceneProxy& Light, const RenderCore::FShadowSettings& Settings, float NearDistance, float FarDistance, Uint32 Resolution, bool FarCascade, FGpuShadow& Map, FDirectionalShadowCull& Cull, Core::TStaticArray<FVector4, 2>& DepthConstants) {
            const FVector Direction{Light.mDirection.Normalized()};
            const FVector Forward{View.mForward.Normalized()};
            const auto Corners{GetCascadeCorners(View, NearDistance, FarDistance)};
            const float NearWidthSquared{(Corners[0] - Forward * NearDistance).LengthSquared()};
            const float FarWidthSquared{(Corners[4] - Forward * FarDistance).LengthSquared()};
            const float CenterDepth{std::clamp((NearDistance + FarDistance) * 0.5f + (FarWidthSquared - NearWidthSquared) / (2.0f * (FarDistance - NearDistance)), NearDistance, FarDistance)};
            const FVector Center{Forward * CenterDepth};
            float RadiusSquared{};

            for (const FVector& Corner : Corners) {
                RadiusSquared = std::max(RadiusSquared, (Corner - Center).LengthSquared());
            }

            constexpr float RadiusStep{(0.01_m).GetBase()};
            constexpr float SnapTexels{4.0f};
            const float Radius{std::max(RadiusStep, std::ceil(std::sqrt(RadiusSquared) / RadiusStep) * RadiusStep)};
            const float Extent{Radius * static_cast<float>(Resolution) / (static_cast<float>(Resolution) - 2.0f * SnapTexels)};
            const FMatrix Rotation{FMatrix::LookTo({}, Direction, LightUp(Direction))};
            const FVector LightCenter{Rotation.TransformPosition(View.mLocation + Center)};
            const float SnapStep{2.0f * Extent * SnapTexels / static_cast<float>(Resolution)};
            const float CenterX{LightCenter.x - std::fmod(LightCenter.x, SnapStep)};
            const float CenterY{LightCenter.y - std::fmod(LightCenter.y, SnapStep)};
            const float DepthExtent{std::max(Radius, (50_m).GetBase())};
            const float DepthRange{2.0f * DepthExtent};
            FMatrix Projection{FMatrix::Orthographic(2.0f * Extent, 2.0f * Extent, LightCenter.z - DepthExtent, LightCenter.z + DepthExtent)};
            Projection(3, 0) = -CenterX / Extent;
            Projection(3, 1) = -CenterY / Extent;

            Map.mViewProjection = Rotation * Projection;
            Map.mSoftness = {Core::Math::Tan(Light.mShadowSourceAngle), 0.5f / Extent, 0.0f, DepthRange};

            const float TexelScale{Radius / static_cast<float>(Resolution)};
            const float BaseBias{Settings.mCSMDepthBias * (0.01_m).GetBase() / DepthRange * Light.mShadowBias};
            const float ConstantBias{BaseBias * std::lerp(1.0f, TexelScale / (0.01_m).GetBase(), Light.mShadowCascadeBiasDistribution)};
            const float SlopeBias{ConstantBias * Settings.mCSMSlopeScaleDepthBias * Light.mShadowSlopeBias};
            Map.mReceiverTransition = BaseBias * TexelScale / (0.01_m).GetBase();
            Map.mReceiverBias = Settings.mCSMReceiverBias;

            DepthConstants = {{{Direction, 1.0f}, {ConstantBias, SlopeBias, 1.0f, 0.0f}}};
            const float MinimumLightDepth{Center.Dot(Direction) - std::max(Radius, (10485.76_m).GetBase())};
            Cull = MakeDirectionalCasterVolume(View, Corners, Direction, MinimumLightDepth, FarCascade);
        }
    }

    bool FDirectionalShadowCull::Intersects(const FBox& Bounds, bool CastFarShadow) const {
        if (mFarCascade && !CastFarShadow) {
            return false;
        }

        const FVector Center{(Bounds.mMinimum + Bounds.mMaximum) * 0.5f - mOrigin};
        const FVector Extent{(Bounds.mMaximum - Bounds.mMinimum) * 0.5f};
        if (Extent.LengthSquared() < mMinimumScreenRadiusSquared * Center.LengthSquared()) {
            return false;
        }

        for (Index_t Index{}; Index < mPlaneCount; ++Index) {
            const FVector4& Plane{mPlanes[Index]};
            const float Distance{Plane.x * Center.x + Plane.y * Center.y + Plane.z * Center.z + Plane.w};
            const float Radius{std::abs(Plane.x) * Extent.x + std::abs(Plane.y) * Extent.y + std::abs(Plane.z) * Extent.z};
            if (Distance + Radius < -(0.001_m).GetBase()) {
                return false;
            }
        }

        return true;
    }

    /**
     * @brief 광원의 그림자 맵이 현재 뷰의 화면에 영향을 줄 수 있는지 검사합니다.
     */
    bool Renderer::FShadowResources::AffectsView(const Engine::FLightSceneProxy& Light, std::span<const FBox> Receivers, std::span<const FBox> StaticCasters, std::span<const FBox> MovableCasters) {
        if (Light.mType == Engine::ELightType::Directional) {
            return !Receivers.empty() && (!StaticCasters.empty() || !MovableCasters.empty());
        }

        const FVector& Center{Light.mPosition};
        const Core::FLength Radius{Light.mAttenuationRadius};
        const FMatrix SpotMatrix{Light.mType == Engine::ELightType::Spot ? FMatrix::LookTo(Center, Light.mDirection, LightUp(Light.mDirection)) * FMatrix::Perspective(std::clamp(Light.mOuterConeAngle * 2.0f, 1_deg, 179_deg), 1.0f, std::min(0.05_m, Radius * 0.01f), Radius) : FMatrix{}};
        const auto IsInRange{[&](const FBox& Bounds) {
            if (Light.mType == Engine::ELightType::Spot) {
                return Renderer::FMeshPass::IsVisible(SpotMatrix, Bounds);
            }

            const float X{std::clamp(Center.x, Bounds.mMinimum.x, Bounds.mMaximum.x) - Center.x};
            const float Y{std::clamp(Center.y, Bounds.mMinimum.y, Bounds.mMaximum.y) - Center.y};
            const float Z{std::clamp(Center.z, Bounds.mMinimum.z, Bounds.mMaximum.z) - Center.z};

            return Core::FArea::FromBase(X * X + Y * Y + Z * Z) <= Radius * Radius;
        }};

        return std::any_of(Receivers.begin(), Receivers.end(), IsInRange) && (std::any_of(StaticCasters.begin(), StaticCasters.end(), IsInRange) || std::any_of(MovableCasters.begin(), MovableCasters.end(), IsInRange));
    }

    /**
     * @brief 그림자 아틀라스·미리보기·셰이더·버퍼·깊이 상태를 필요할 때 생성합니다.
     */
    bool Renderer::FShadowResources::CreateResources(ID3D11Device* Device) {
        const bool ResourcesReady{mPreview != nullptr && mSampler != nullptr && mViewBuffer.IsCreated() && mPreviewDepthState != nullptr && mPreviewVertexShader != nullptr && mPreviewPixelShader != nullptr};
        if (ResourcesReady && mAtlas != nullptr && mAtlas->GetSizeX() == mAtlasSize) {
            return true;
        }

        auto Atlas{CoreUObject::NewObject<Asset::UTexture2D>()};
        if (!Atlas->Configure(mAtlasSize, mAtlasSize, Asset::ETextureFormat::D24S8, Asset::ETextureUsage::DepthStencil | Asset::ETextureUsage::ShaderResource) || !Atlas->CreateResources(Device)) {
            return false;
        }

        if (ResourcesReady) {
            mAtlas = std::move(Atlas);
            mTileCache.Clear();
            mPreviewDirty = true;
            return true;
        }

        auto Preview{CoreUObject::NewObject<Asset::UTexture2D>()};

        if (!Preview->Configure(2048, 2048, Asset::ETextureFormat::RGBA8, Asset::ETextureUsage::RenderTarget | Asset::ETextureUsage::ShaderResource) || !Preview->CreateResources(Device)) {
            return false;
        }

        Microsoft::WRL::ComPtr<ID3DBlob> PreviewVertexCode{};
        Microsoft::WRL::ComPtr<ID3DBlob> PreviewPixelCode{};

        if (!CompileShadow("PreviewVertex", "vs_5_0", PreviewVertexCode) || !CompileShadow("PreviewPixel", "ps_5_0", PreviewPixelCode)) {
            return false;
        }

        mPreviewVertexShader.Reset();
        mPreviewPixelShader.Reset();
        mSampler.Reset();
        mPreviewDepthState.Reset();
        mViewBuffer.Reset();

        D3D11_SAMPLER_DESC Sampler{};
        Sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        Sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        Sampler.MaxLOD = D3D11_FLOAT32_MAX;

        D3D11_DEPTH_STENCIL_DESC Depth{};
        Depth.DepthEnable = false;
        Depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        Depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;

        Core::FString Error{};

        if (FAILED(Device->CreateVertexShader(PreviewVertexCode->GetBufferPointer(), PreviewVertexCode->GetBufferSize(), nullptr, mPreviewVertexShader.GetAddressOf())) || FAILED(Device->CreatePixelShader(PreviewPixelCode->GetBufferPointer(), PreviewPixelCode->GetBufferSize(), nullptr, mPreviewPixelShader.GetAddressOf())) || FAILED(Device->CreateSamplerState(&Sampler, mSampler.GetAddressOf())) || !mViewBuffer.Create(Device, Error) || FAILED(Device->CreateDepthStencilState(&Depth, mPreviewDepthState.GetAddressOf()))) {
            return false;
        }

        mAtlas = std::move(Atlas);
        mPreview = std::move(Preview);
        mTileCache.Clear();
        mCasterSignatures.clear();
        // 정적 캐스케이드는 별도 텍스처를 쓰며, Build가 이번 프레임에 사용할 슬롯을 이미 준비했습니다.
        mPreviewDirty = true;

        return true;
    }

    /**
     * @brief 광원 우선순위에 따라 그림자 타일과 캐스케이드·큐브 면 행렬을 구성합니다.
     */
    void Renderer::FShadowResources::Build(const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const Renderer::FViewVisibility* Visibility, RenderCore::FRenderStats& Stats) {
        mAllocator.Reset();
        mAtlasNeedsCapacity = false;
        mStickyOverflow = false;

        // 지난번 자리를 먼저 잡아 두어, 다른 광원이 바뀌어도 이 광원 타일 위치가 그대로 남게 합니다.
        constexpr Uint64 StickyLifetime{300};
        std::erase_if(mStickyBlocks, [this](auto& Entry) {
            Entry.second.mReserved = Entry.first.mScene == mSceneIdentity && Entry.second.mLastFrame + StickyLifetime >= mFrameNumber && mAllocator.AllocateAt(Entry.second.mBlock);
            return !Entry.second.mReserved;
        });
        const bool HasSticky{!mStickyBlocks.empty()};
        Stats.mShadowAllocatedBytes = 0;
        Stats.mShadowDroppedLights = 0;
        Stats.mShadowReducedLights = 0;
        Stats.mShadowSkippedLights = 0;
        mMaps.clear();
        mTileDepths.clear();
        mTiles.clear();
        mLightRanges.assign(Scene.GetLights().size(), {});
        mDirectionalShadowStart = 0;
        mDirectionalShadowCount = 0;
        mDirectionalShadowDirection = {};

        Core::TArray<FBox> MovableCasterBounds{};
        Core::TArray<FBox> ReceiverBounds{};

        // 정적 캐스터가 적으면 다시 그리는 비용보다 블록 복사 비용이 커서 나누지 않습니다.
        // CascadeBench(정적 1·스키닝 24)는 CSM이 0.36 → 0.54ms로 늘었고 VillageFull(정적 11,879·스키닝 49)은 2.12 → 1.46ms로 줄었습니다.
        constexpr Uint32 MinimumStaticCasters{256};
        Uint32 StaticCasters{};
        mSplitStaticCasters = false;

        if (mSettings.mThrottleFarCascades) {
            mStaticCasterRevision = Scene.GetStaticCasterRevision(&StaticCasters);
            mSplitStaticCasters = StaticCasters >= MinimumStaticCasters;
        }

        const auto Primitives{Scene.GetPrimitiveVisibilityData()};

        if (Visibility != nullptr && !Visibility->Matches(Family.mView.mViewProjection)) {
            Visibility = nullptr;
        }

        const Renderer::FViewFrustum Frustum{Family.mView.mViewProjection};
        const auto IsReceiverInView{[&](Index_t Index) {
            const auto& Primitive{Primitives[Index]};
            return Primitive.ReceivesShadow() && (Visibility != nullptr ? Visibility->IsInFrustum(Index) : Frustum.Intersects(Primitive.GetBounds()));
        }};

        // 방향광은 뷰에 수신자와 캐스터가 하나씩만 있으면 되므로, 경계 배열은 지역광이 처음 물을 때만 모읍니다.
        // 그림자 광원이 없는 장면은 장면을 전혀 돌지 않습니다.
        std::optional<bool> HasReceiverInView{};
        const auto FindReceiverInView{[&] {
            if (!HasReceiverInView.has_value()) {
                HasReceiverInView = false;

                for (Index_t Index{}; Index < Primitives.size() && !*HasReceiverInView; ++Index) {
                    HasReceiverInView = IsReceiverInView(Index);
                }
            }

            return *HasReceiverInView;
        }};

        bool BoundsCollected{};
        const auto CollectBounds{[&] {
            if (BoundsCollected) {
                return;
            }

            BoundsCollected = true;

            // 움직이지 않는 캐스터의 경계는 배치가 바뀔 때만 다시 모으고, 움직이는 캐스터만 매 프레임 그 목록에서 모읍니다.
            if (const Core::FRevision Layout{Scene.GetStaticCasterLayoutRevision()}; !(mStaticCasterBoundsLayout == Layout)) {
                const auto& ScenePrimitives{Scene.GetPrimitives()};
                mStaticCasterBounds.clear();

                // 영향 판정의 캐스터는 깊이 패스와 달리 파티클도 포함합니다(FScene::IsShadowCaster와 같은 조건).
                for (Index_t Index{}; Index < Primitives.size(); ++Index) {
                    if (Primitives[Index].CastsShadow() && !Renderer::FScene::IsMovableCaster(ScenePrimitives[Index])) {
                        mStaticCasterBounds.push_back(Primitives[Index].GetBounds());
                    }
                }

                mStaticCasterBoundsLayout = Layout;
            }

            for (const Index_t Index : Scene.GetMovableCasters()) {
                if (Primitives[Index].CastsShadow()) {
                    MovableCasterBounds.push_back(Primitives[Index].GetBounds());
                }
            }

            // 수신자는 절두체 안에 있어야 하므로, 가시성 판정이 있으면 장면 전체 대신 절두체 안 목록만 훑습니다.
            if (Visibility != nullptr) {
                for (const Index_t Index : Visibility->GetInFrustumPrimitives()) {
                    if (IsReceiverInView(Index)) {
                        ReceiverBounds.push_back(Primitives[Index].GetBounds());
                    }
                }
            } else {
                for (Index_t Index{}; Index < Primitives.size(); ++Index) {
                    if (IsReceiverInView(Index)) {
                        ReceiverBounds.push_back(Primitives[Index].GetBounds());
                    }
                }
            }
        }};

        Core::TArray<Index_t> Order{};
        Order.resize(Scene.GetLights().size());
        std::iota(Order.begin(), Order.end(), 0u);
        std::stable_sort(Order.begin(), Order.end(), [&Scene](Index_t First, Index_t Second) {
            const Engine::FLightSceneProxy& A{Scene.GetLights()[First]};
            const Engine::FLightSceneProxy& B{Scene.GetLights()[Second]};
            return A.mShadowResolution * A.mShadowResolutionScale > B.mShadowResolution * B.mShadowResolutionScale;
        });

        bool HasDirectional{};

        for (Index_t LightIndex : Order) {
            const Engine::FLightSceneProxy& Light{Scene.GetLights()[LightIndex]};

            if (!Light.mVisible || Light.mIntensity <= 0.0f || !Light.mCastShadows || Light.mType == Engine::ELightType::Ambient) {
                continue;
            }

            if (Light.mType == Engine::ELightType::Directional && HasDirectional) {
                ++Stats.mShadowDroppedLights;

                continue;
            }

            const bool Directional{Light.mType == Engine::ELightType::Directional};
            const Engine::FStaticLightmap* Lightmap{Directional ? Scene.GetStaticLightmap() : nullptr};
            const bool BakedLocal{Scene.GetStaticLocalShadowIndex(Light) != 0};
            const bool DynamicCastersOnly{BakedLocal || (Light.mMobility == Engine::EComponentMobility::Stationary && Lightmap != nullptr && Lightmap->MatchesLight(Light))};
            if (DynamicCastersOnly) {
                const auto& DynamicCasters{Scene.GetDynamicDirectionalCasters()};
                if (Directional) {
                    mCascadeCache.clear();
                }
                const bool HasCaster{Directional ? !DynamicCasters.empty() : std::ranges::any_of(DynamicCasters, [&](Index_t Index) {
                    return IntersectsSphere(Primitives[Index].GetBounds(), Light.mPosition, Light.mAttenuationRadius.GetBase());
                })};
                if (!HasCaster) {
                    ++Stats.mShadowSkippedLights;
                    continue;
                }
            }

            if (mSettings.mSkipUnseenLights) {
                bool Affects{};

                if (Light.mType == Engine::ELightType::Directional) {
                    Affects = Scene.GetShadowCasterCount() > 0 && FindReceiverInView();
                } else {
                    CollectBounds();
                    Affects = AffectsView(Light, ReceiverBounds, mStaticCasterBounds, MovableCasterBounds);
                }

                if (!Affects) {
                    ++Stats.mShadowSkippedLights;

                    continue;
                }
            }

            const bool CubeShadow{Light.mType == Engine::ELightType::Point || Light.mType == Engine::ELightType::Rect};
            const Engine::FSceneView& View{Family.mView};
            const float ProjectionDepth{View.mProjection(2, 2)};
            const float CameraNear{-View.mProjection(3, 2) / ProjectionDepth};
            const float CameraFar{View.mOrthographic ? (1.0f - View.mProjection(3, 2)) / ProjectionDepth : ProjectionDepth > 1.0f ? -View.mProjection(3, 2) / (ProjectionDepth - 1.0f) : std::numeric_limits<float>::max()};
            const Uint32 RequestedNearCount{mSettings.mCascadeOverride != 0 ? mSettings.mCascadeOverride : Light.mCascadeCount};
            const float NearShadowEnd{std::min(CameraFar, Light.mShadowDistance.GetBase())};
            constexpr float MinimumCascadeSpan{(0.01_m).GetBase()};
            const Uint32 NearCount{Directional && Light.mShadowDistance > 0_m && NearShadowEnd > CameraNear + MinimumCascadeSpan ? std::min(10u, RequestedNearCount) : 0u};
            const float FarShadowStart{NearCount > 0 ? NearShadowEnd : std::max(CameraNear, NearShadowEnd)};
            const float FarShadowEnd{std::min(CameraFar, Light.mFarShadowDistance.GetBase())};
            const Uint32 FarCount{Directional && FarShadowEnd > FarShadowStart + MinimumCascadeSpan ? std::min(4u, Light.mFarShadowCascadeCount) : 0u};
            const Uint32 Count{Directional ? NearCount + FarCount : CubeShadow ? 6u : 1u};
            if (Count == 0) {
                continue;
            }
            const Uint32 Requested{std::bit_ceil(static_cast<Uint32>(std::clamp(Light.mShadowResolution * Light.mShadowResolutionScale, 64.0f, 8192.0f)))};
            const Core::FAngle FieldOfView{CubeShadow ? 90_deg : std::clamp(Light.mOuterConeAngle * 2.0f, 1_deg, 179_deg)};
            const bool ScaleMaps{DynamicCastersOnly && (Directional ? mSettings.mScaleBakedCsm : mSettings.mScaleBakedLocalMaps)};
            Uint32 Desired{Requested};
            if (ScaleMaps && !Directional) {
                FLightCasters& Casters{mLightCasters[Light.mId]};
                Desired = SelectLocalShadowResolution(View, Light, Requested, Casters.mDynamicResolution);
                Casters.mDynamicResolution = Desired;
                Casters.mLastFrame = mFrameNumber;
            }
            Uint32 Size{Desired};
            Core::TStaticArray<Renderer::FShadowAtlasBlock, 14> Blocks{};
            Core::TStaticArray<bool, 14> ActiveFaces{};
            bool HasFace{};
            for (Index_t Face{}; Face < Count; ++Face) {
                const FVector& Direction{CubeShadow ? CubeDirections[Face] : Light.mDirection};
                ActiveFaces[Face] = Directional || !mSettings.mCullEmptyDynamicFaces || IsLocalShadowFaceInView(View, Light, Direction, FieldOfView);
                HasFace |= ActiveFaces[Face];
            }

            if (!HasFace) {
                ++Stats.mShadowSkippedLights;
                continue;
            }

            // 모든 면이 들어가지 않으면 이 광원의 할당을 되돌립니다. 할당기 전체를 복사하지 않고 바뀐 노드만 되돌립니다.
            const Renderer::FShadowAtlasAllocator::FCheckpoint Saved{mAllocator.Checkpoint()};
            bool Allocated{};

            while (Size >= 64) {
                mAllocator.Rollback(Saved);
                Allocated = true;

                for (Index_t Face{}; Face < Count; ++Face) {
                    if (!ActiveFaces[Face]) {
                        continue;
                    }

                    const Uint32 FaceSize{ScaleMaps && Directional ? std::max(64u, Size >> std::min<Index_t>(Face, 2)) : Size};
                    const auto Sticky{mStickyBlocks.find({mSceneIdentity, Light.mId, Face})};
                    if (Sticky != mStickyBlocks.end() && Sticky->second.mReserved && Sticky->second.mBlock.mSize == FaceSize) {
                        Blocks[Face] = Sticky->second.mBlock;
                        continue;
                    }
                    const auto Block{mAllocator.Allocate(FaceSize)};

                    if (!Block.has_value()) {
                        Allocated = false;
                        break;
                    }
                    Blocks[Face] = *Block;
                }

                if (Allocated) {
                    break;
                }

                Size /= 2;
            }

            if (HasSticky && (!Allocated || Size < Desired)) {
                // 지켜 둔 자리 때문에 모자랐을 수 있으므로, Prepare가 지켜 둔 자리 없이 다시 빌드합니다.
                mStickyOverflow = true;
            }
            mAtlasNeedsCapacity |= Size < Desired;
            if (!Allocated) {
                mAllocator.Rollback(Saved);
                ++Stats.mShadowDroppedLights;

                continue;
            }

            Stats.mShadowReducedLights += Size < Desired;
            for (Index_t Face{}; Face < Count; ++Face) {
                if (ActiveFaces[Face]) {
                    FStickyBlock& Sticky{mStickyBlocks[{mSceneIdentity, Light.mId, Face}]};
                    Sticky.mBlock = Blocks[Face];
                    Sticky.mLastFrame = mFrameNumber;
                    Sticky.mReserved = false;
                }
            }
            HasDirectional = HasDirectional || Light.mType == Engine::ELightType::Directional;
            mLightRanges[LightIndex] = {static_cast<Uint32>(mMaps.size()) + 1, Count};

            if (Directional) {
                mDirectionalShadowStart = mLightRanges[LightIndex][0] - 1;
                mDirectionalShadowCount = Count;
                mDirectionalShadowDirection = Light.mDirection;
            }

            const float ShadowEnd{FarCount > 0 ? FarShadowEnd : NearShadowEnd};
            const bool AutomaticBias{!Directional && Light.mShadowBiasMode == Engine::EShadowBiasMode::Auto};
            const Engine::EShadowBiasPreset BiasPreset{ValidBiasPreset(Light.mShadowBiasPreset)};
            const Engine::EShadowBiasPreset SlopeBiasPreset{ValidBiasPreset(Light.mShadowSlopeBiasPreset)};
            const Index_t FirstMap{mMaps.size()};

            for (Index_t Face{}; Face < Count; ++Face) {
                const Renderer::FShadowAtlasBlock& Block{Blocks[Face]};
                if (!ActiveFaces[Face]) {
                    mMaps.emplace_back();
                    mTileDepths.emplace_back();
                    mTiles.push_back({Light.mId, {}, Face, 0});
                    continue;
                }

                const Uint32 Resolution{Block.mSize - Guard * 2};
                Renderer::FGpuShadow Map{};
                Map.mAtlasRectangle = {static_cast<float>(Block.mX + Guard) / mAtlasSize, static_cast<float>(Block.mY + Guard) / mAtlasSize, static_cast<float>(Resolution) / mAtlasSize, static_cast<float>(Resolution) / mAtlasSize};
                Map.mSharpen = Light.mShadowSharpen;
                Map.mInverseAtlasSize = 1.0f / mAtlasSize;

                FTileDepth Tile{Block, BiasPreset, SlopeBiasPreset};
                Tile.mDynamicCastersOnly = DynamicCastersOnly;

                if (Directional) {
                    const bool FarCascade{Face >= NearCount};
                    const Uint32 SplitIndex{FarCascade ? static_cast<Uint32>(Face) - NearCount : static_cast<Uint32>(Face)};
                    const Uint32 SplitCount{FarCascade ? FarCount : NearCount};
                    const float Start{FarCascade ? FarShadowStart : CameraNear};
                    const float End{FarCascade ? FarShadowEnd : NearShadowEnd};
                    const float SplitNear{GetCascadeSplit(Start, End, Light.mCascadeDistributionExponent, SplitIndex, SplitCount)};
                    const float SplitFar{GetCascadeSplit(Start, End, Light.mCascadeDistributionExponent, SplitIndex + 1, SplitCount)};
                    const float Transition{(SplitFar - SplitNear) * Light.mCascadeTransitionFraction};
                    const bool Last{Face + 1 == Count};
                    const float ProjectionFar{Last ? SplitFar : std::min(ShadowEnd, SplitFar + Transition)};
                    const float FadeStart{ShadowEnd - std::abs(ShadowEnd) * Light.mShadowDistanceFadeoutFraction};

                    Tile.mBiasPreset = Engine::EShadowBiasPreset::Level0;
                    Tile.mSlopeBiasPreset = Engine::EShadowBiasPreset::Level0;
                    SetupDirectionalCascade(View, Light, mSettings, SplitNear, std::max(SplitNear + MinimumCascadeSpan, ProjectionFar), Resolution, FarCascade, Map, Tile.mDirectionalCull.emplace(), Tile.mDepthConstants);
                    Map.mCascade = {SplitNear, ProjectionFar, SplitFar, FadeStart};

                    // 0번 외 캐스케이드는 정적 캐스터 깊이를 따로 캐시하고 움직이는 캐스터는 매 프레임 그 위에 그립니다.
                    // 쉬는 차례이고 정적 캐스터·깊이 상수가 같으며 지금 카메라 구간이 예전 투영 안에 있으면 예전 행렬을 그대로 써서 정적 깊이를 다시 그리지 않습니다.
                    // 캐스케이드 거리(mCascade)는 지금 카메라 기준 값을 그대로 써서 어느 캐스케이드를 고를지는 매 프레임 정확하게 둡니다.
                    Tile.mSplitCasters = !DynamicCastersOnly && mSplitStaticCasters && Face > 0;

                    if (Tile.mSplitCasters) {
                        if (mCascadeCache.size() <= Face) {
                            mCascadeCache.resize(Face + 1);
                        }
                        const FCascadeCache& Cached{mCascadeCache[Face]};

                        if (!IsCascadeDue(Face, mFrameNumber) && Cached.mValid && Cached.mLightId == Light.mId && Cached.mDepth != nullptr && Cached.mDepth->GetSizeX() == Block.mSize && Cached.mDepthConstants == Tile.mDepthConstants && Cached.mStaticCasters == mStaticCasterRevision && CascadeCovers(Cached.mViewProjection, View, SplitNear, ProjectionFar, Resolution)) {
                            Map.mViewProjection = Cached.mViewProjection;
                            Tile.mReuseStatic = true;
                        }
                    }
                } else {
                    const FVector Direction{CubeShadow ? CubeDirections[Face] : Light.mDirection};
                    const Core::FLength NearPlane{std::min(0.05_m, Light.mAttenuationRadius * 0.01f)};

                    Map.mViewProjection = FMatrix::LookTo(Light.mPosition, Direction, LightUp(Direction)) * FMatrix::Perspective(FieldOfView, 1.0f, NearPlane, Light.mAttenuationRadius);
                    Tile.mLightPosition = Light.mPosition;
                    Tile.mLightRadius = Light.mAttenuationRadius.GetBase();
                    Map.mSoftness = {Light.mShadowSourceRadius.GetBase(), 0.5f / Core::Math::Tan(FieldOfView * 0.5f), NearPlane.GetBase(), Light.mAttenuationRadius.GetBase()};
                }

                mMaps.push_back(Map);
                mTileDepths.push_back(std::move(Tile));
                mTiles.push_back({Light.mId, {static_cast<float>(Block.mX) / mAtlasSize, static_cast<float>(Block.mY) / mAtlasSize, static_cast<float>(Block.mSize) / mAtlasSize, static_cast<float>(Block.mSize) / mAtlasSize}, Face, Resolution});

                Stats.mShadowAllocatedBytes += static_cast<std::size_t>(Block.mSize) * Block.mSize * 4;
            }

            if (AutomaticBias) {
                for (Index_t Index{FirstMap}; Index < mMaps.size(); ++Index) {
                    if (!HasTileDepth(Index)) {
                        continue;
                    }

                    const Renderer::FGpuShadow& Map{mMaps[Index]};
                    FTileDepth& Tile{mTileDepths[Index]};
                    Tile.mBiasPreset = SelectDepthBiasPreset(Map, mTiles[Index].mResolution);
                    Tile.mSlopeBiasPreset = SelectSlopeBiasPreset(Map, mSettings);
                }
            }
        }

        Stats.mShadowMaps = static_cast<Uint32>(mMaps.size());
    }

    /**
     * @brief 구성한 그림자 맵의 샘플링 정보를 GPU 구조화 버퍼에 업로드합니다.
     */
    bool Renderer::FShadowResources::Upload(ID3D11Device* Device, ID3D11DeviceContext* Context) {
        Core::FString Error{};

        // 그림자 맵이 없어도 셰이더가 읽을 뷰가 있어야 하므로 최소 한 칸을 확보합니다.
        if (!mShadowBuffer.Reserve(Device, std::max<Uint64>(mMaps.size(), 1), Error)) {
            return false;
        }

        return mMaps.empty() || mShadowBuffer.Upload(Context, mMaps, Error);
    }

    /**
     * @brief 현재 뷰에 필요한 광원별 그림자 타일과 행렬을 구성하고 샘플링 정보를 업로드합니다.
     */
    bool Renderer::FShadowResources::Prepare(ID3D11Device* Device, ID3D11DeviceContext* Context, const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const Renderer::FViewVisibility* Visibility, const RenderCore::FShadowSettings& Settings, RenderCore::FRenderStats& Stats, bool MeshLodEnabled) {
        Unbind(Context);

        if (mSettings.mCompactAtlas != Settings.mCompactAtlas) {
            mAtlasSize = Settings.mCompactAtlas ? CompactAtlasSize : AtlasSize;
            mAllocator = Renderer::FShadowAtlasAllocator{mAtlasSize};
            mStickyBlocks.clear();
        }

        if (mSceneIdentity != Scene.GetIdentity()) {
            mSceneIdentity = Scene.GetIdentity();
            mStickyBlocks.clear();
            mCasterSignatures.clear();
            mLightCasters.clear();
        }

        mSettings = Settings;
        mEnabled = false;
        mMaps.clear();
        mTileDepths.clear();
        mTiles.clear();
        mLightRanges.assign(Scene.GetLights().size(), {});

        if (mSampler == nullptr) {
            D3D11_SAMPLER_DESC Sampler{};
            Sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
            Sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            Sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            Sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            Sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
            Sampler.MaxLOD = D3D11_FLOAT32_MAX;

            if (FAILED(Device->CreateSamplerState(&Sampler, mSampler.GetAddressOf()))) {
                return false;
            }
        }

        Core::FString DepthBufferError{};
        if (!mDepthBuffer.IsCreated() && !mDepthBuffer.Create(Device, DepthBufferError)) {
            return false;
        }

        Stats.mDirectionalLights = 0;
        Stats.mPointLights = 0;
        Stats.mSpotLights = 0;
        Stats.mRectLights = 0;
        Stats.mShadowMaps = 0;
        Stats.mShadowDrawCalls = 0;
        Stats.mShadowAllocatedBytes = 0;
        Stats.mShadowDroppedLights = 0;
        Stats.mShadowReducedLights = 0;
        Stats.mShadowSkippedLights = 0;
        Stats.mShadowCachedTiles = 0;

        for (const Engine::FLightSceneProxy& Light : Scene.GetLights()) {
            if (Light.mVisible && Light.mIntensity > 0.0f) {
                Stats.mDirectionalLights += Light.mType == Engine::ELightType::Directional;
                Stats.mPointLights += Light.mType == Engine::ELightType::Point;
                Stats.mSpotLights += Light.mType == Engine::ELightType::Spot;
                Stats.mRectLights += Light.mType == Engine::ELightType::Rect;
            }
        }

        const bool SupportsShadows{Family.mViewMode == Engine::EViewMode::Lit_Lambert || Family.mViewMode == Engine::EViewMode::Lit_Phong};

        if (SupportsShadows && Family.mShowFlags.mShadows && Family.mShowFlags.mPrimitives) {
            Build(Scene, Family, Visibility, Stats);
            if (mStickyOverflow) {
                mStickyBlocks.clear();
                Build(Scene, Family, Visibility, Stats);
            }
            if (mAtlasNeedsCapacity && mAtlasSize < AtlasSize) {
                mAtlasSize = AtlasSize;
                mAllocator = Renderer::FShadowAtlasAllocator{mAtlasSize};
                mStickyBlocks.clear();
                Build(Scene, Family, Visibility, Stats);
            }
        }

        if (mMaps.empty()) {
            Stats.mShadowAtlasBytes = mAtlas != nullptr ? mAtlas->GetResourceBytes() + mPreview->GetResourceBytes() : 0;

            return true;
        }

        const bool ResourcesCreated{CreateResources(Device)};
        if (ResourcesCreated) {
            mCasterRevision = Scene.GetCasterRevision();
            UpdateCasterSignatures(Scene, Family, MeshLodEnabled);
            Stats.mShadowMaps = static_cast<Uint32>(std::ranges::count_if(mMaps, [](const FGpuShadow& Map) {
                return Map.mAtlasRectangle.z > 0.0f;
            }));
        }

        if (!ResourcesCreated || !Upload(Device, Context)) {
            mMaps.clear();
            mTileDepths.clear();
            mTiles.clear();
            mLightRanges.assign(Scene.GetLights().size(), {});

            return false;
        }

        Stats.mShadowAtlasBytes = mAtlas->GetResourceBytes() + mPreview->GetResourceBytes();

        // 캐스케이드마다 따로 둔 정적 캐스터 깊이도 그림자 메모리에 넣습니다.
        for (const FCascadeCache& Cached : mCascadeCache) {
            Stats.mShadowAtlasBytes += Cached.mDepth != nullptr ? Cached.mDepth->GetResourceBytes() : 0;
        }
        return true;
    }

    void Renderer::FShadowResources::BuildStaticCasterCells(const Renderer::FScene& Scene, Core::FRevision Layout) {
        constexpr float CellSize{(16.0_m).GetBase()};
        const auto& Primitives{Scene.GetPrimitives()};
        Core::TMap<Uint64, Index_t> CellsByLocation{};
        mStaticCasterCells.clear();

        for (Index_t Index{}; Index < Primitives.size(); ++Index) {
            const Renderer::FScenePrimitive& Primitive{Primitives[Index]};

            if (!Renderer::FScene::IsShadowDepthCaster(Primitive) || Renderer::FScene::IsMovableCaster(Primitive)) {
                continue;
            }

            const FBox& Bounds{Primitive.mProxy->mBounds};
            const Uint32 X{std::bit_cast<Uint32>(std::floor(std::midpoint(Bounds.mMinimum.x, Bounds.mMaximum.x) / CellSize))};
            const Uint32 Y{std::bit_cast<Uint32>(std::floor(std::midpoint(Bounds.mMinimum.y, Bounds.mMaximum.y) / CellSize))};
            const Uint64 Key{(static_cast<Uint64>(X) << 32) | Y};
            const auto [Position, Inserted]{CellsByLocation.try_emplace(Key, mStaticCasterCells.size())};

            if (Inserted) {
                mStaticCasterCells.emplace_back().mBounds = Bounds;
            } else {
                FBox& CellBounds{mStaticCasterCells[Position->second].mBounds};
                CellBounds.mMinimum = CellBounds.mMinimum.Min(Bounds.mMinimum);
                CellBounds.mMaximum = CellBounds.mMaximum.Max(Bounds.mMaximum);
            }

            mStaticCasterCells[Position->second].mIndices.push_back(Index);
        }

        mStaticCellLayout = Layout;
    }

    void Renderer::FShadowResources::CollectStaticCasters(const Renderer::FScene& Scene, Core::FRevision Layout, const FVector& Center, float Radius, Core::TArray<Index_t>& Candidates) {
        const auto& Primitives{Scene.GetPrimitives()};
        Candidates.clear();

        if (mTiles.front().mLightId == mTiles.back().mLightId || Primitives.size() < 256) {
            for (Index_t Index{}; Index < Primitives.size(); ++Index) {
                const Renderer::FScenePrimitive& Primitive{Primitives[Index]};

                if (Renderer::FScene::IsShadowDepthCaster(Primitive) && !Renderer::FScene::IsMovableCaster(Primitive) && IntersectsSphere(Primitive.mProxy->mBounds, Center, Radius)) {
                    Candidates.push_back(Index);
                }
            }

            return;
        }

        if (mStaticCellLayout != Layout) {
            BuildStaticCasterCells(Scene, Layout);
        }

        for (const FStaticCasterCell& Cell : mStaticCasterCells) {
            if (!IntersectsSphere(Cell.mBounds, Center, Radius)) {
                continue;
            }

            for (const Index_t Index : Cell.mIndices) {
                if (IntersectsSphere(Primitives[Index].mProxy->mBounds, Center, Radius)) {
                    Candidates.push_back(Index);
                }
            }
        }

        std::sort(Candidates.begin(), Candidates.end());
    }

    void Renderer::FShadowResources::UpdateCasterSignatures(const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, bool MeshLodEnabled) {
        static Core::FStat Rebuilds{"shadow", "Caster hash rebuilt lights"};
        static Core::FStat StaticRebuilds{"shadow", "Static caster candidates rebuilt lights"};
        const auto& Primitives{Scene.GetPrimitives()};
        const Core::FRevision StaticLayout{Scene.GetStaticCasterLayoutRevision()};
        const Core::FRevision LandscapeLayout{Scene.GetLandscapeLayoutRevision()};
        const std::span<const Index_t> MovableCasters{Scene.GetMovableNonLandscapeCasters()};
        Core::TArray<Index_t> MovableCandidates{};
        Core::TArray<Index_t> DynamicCandidates{};

        // Build는 한 광원의 타일(점광원 6면, 스포트 1장)을 연속으로 쌓으므로 광원 단위로 묶어 처리합니다.
        for (Index_t First{}; First < mTiles.size();) {
            Index_t End{First + 1};

            while (End < mTiles.size() && mTiles[End].mLightId == mTiles[First].mLightId) {
                ++End;
            }

            Index_t FirstActive{First};
            while (FirstActive < End && !HasTileDepth(FirstActive)) {
                ++FirstActive;
            }

            if (FirstActive == End) {
                First = End;
                continue;
            }

            const FTileDepth& FirstTile{mTileDepths[FirstActive]};
            if (FirstTile.mDirectionalCull.has_value()) {
                if (FirstTile.mDynamicCastersOnly && (mSettings.mDynamicCasterLod || mSettings.mCullEmptyDynamicFaces)) {
                    for (Index_t Index{First}; Index < End; ++Index) {
                        UpdateTileCasters(Index, Scene, Family, Scene.GetDynamicDirectionalCasters(), MeshLodEnabled);
                    }
                }

                First = End;

                continue;
            }

            // 광원 구 밖의 캐스터는 어느 면에도 들어갈 수 없으므로 후보에서 뺍니다.
            // 정적 캐스터는 배치나 광원 구가 바뀔 때만 장면을 훑고, 지형은 지형 배치나 광원 구가 바뀔 때만 지형 목록을 훑습니다.
            // 위치나 포즈가 실제로 바뀌는 나머지 움직이는 캐스터만 매 프레임 그 목록에서 고릅니다.
            const FVector& Center{FirstTile.mLightPosition};
            const float Radius{FirstTile.mLightRadius};
            FLightCasters& Casters{mLightCasters[mTiles[First].mLightId]};
            Casters.mLastFrame = mFrameNumber;

            const bool DynamicCastersOnly{FirstTile.mDynamicCastersOnly};
            const bool SphereChanged{!(Casters.mCenter == Center) || Casters.mRadius != Radius};

            if (DynamicCastersOnly) {
                Casters.mLandscape.clear();
                Casters.mLandscapeLayout = {};
            } else if (Casters.mLandscapeLayout != LandscapeLayout || SphereChanged) {
                Casters.mLandscape.clear();

                for (const Index_t Index : Scene.GetLandscapePrimitives()) {
                    if (Renderer::FScene::IsShadowDepthCaster(Primitives[Index]) && IntersectsSphere(Primitives[Index].mProxy->mBounds, Center, Radius)) {
                        Casters.mLandscape.push_back(Index);
                    }
                }

                Casters.mLandscapeLayout = LandscapeLayout;
            }

            if (!DynamicCastersOnly && (Casters.mStaticLayout != StaticLayout || SphereChanged)) {
                StaticRebuilds.Add();
                CollectStaticCasters(Scene, StaticLayout, Center, Radius, Casters.mStatic);
                Casters.mStaticLayout = StaticLayout;
                Casters.mCenter = Center;
                Casters.mRadius = Radius;
            }

            MovableCandidates.clear();

            const std::span<const Index_t> DynamicCasters{DynamicCastersOnly ? std::span<const Index_t>{Scene.GetDynamicDirectionalCasters()} : MovableCasters};

            for (const Index_t Index : DynamicCasters) {
                const Renderer::FScenePrimitive& Primitive{Primitives[Index]};

                if (Renderer::FScene::IsShadowDepthCaster(Primitive) && IntersectsSphere(Primitive.mProxy->mBounds, Center, Radius)) {
                    MovableCandidates.push_back(Index);

                    if (DynamicCastersOnly && Primitive.mProxy->GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape) {
                        Casters.mLandscape.push_back(Index);
                    }
                }
            }

            // 세 목록 모두 오름차순이므로 합쳐도 장면 배열 순서가 유지되어, 장면 전체를 돌 때와 같은 순서로 드로 명령이 쌓입니다.
            if (DynamicCastersOnly) {
                Casters.mAll.assign(MovableCandidates.begin(), MovableCandidates.end());
            } else {
                DynamicCandidates.resize(Casters.mLandscape.size() + MovableCandidates.size());
                std::merge(Casters.mLandscape.begin(), Casters.mLandscape.end(), MovableCandidates.begin(), MovableCandidates.end(), DynamicCandidates.begin());
                Casters.mAll.resize(Casters.mStatic.size() + DynamicCandidates.size());
                std::merge(Casters.mStatic.begin(), Casters.mStatic.end(), DynamicCandidates.begin(), DynamicCandidates.end(), Casters.mAll.begin());
            }

            bool Rebuilt{};
            for (Index_t Index{First}; Index < End; ++Index) {
                if (HasTileDepth(Index)) {
                    Rebuilt |= UpdateTileCasters(Index, Scene, Family, Casters.mAll, MeshLodEnabled);
                }
            }
            if (Rebuilt) {
                Rebuilds.Add();
            }

            First = End;
        }

        // 한동안 그림자를 그리지 않은 광원의 후보는 지웁니다.
        constexpr Uint64 LightCasterLifetime{600};
        std::erase_if(mLightCasters, [this](const auto& Entry) {
            return Entry.second.mLastFrame + LightCasterLifetime < mFrameNumber;
        });

        if (mFrameNumber % 64 == 0) {
            std::erase_if(mCasterSignatures, [this](const auto& Entry) {
                return Entry.second.mLastFrame + 600 < mFrameNumber;
            });
        }
    }

    bool Renderer::FShadowResources::UpdateTileCasters(Index_t Index, const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, std::span<const Index_t> Candidates, bool MeshLodEnabled) {
        FGpuShadow& Map{mMaps[Index]};
        FTileDepth& Tile{mTileDepths[Index]};
        const bool Directional{Tile.mDirectionalCull.has_value()};
        const bool Cull{Tile.mDynamicCastersOnly && mSettings.mCullEmptyDynamicFaces};
        const bool SelectLod{Tile.mDynamicCastersOnly && mSettings.mDynamicCasterLod && MeshLodEnabled && Family.mForcedMeshLod == InvalidIndex};
        const Uint64 LodConfiguration{MixBits(static_cast<Uint64>(Family.mForcedMeshLod)) ^ static_cast<Uint64>(MeshLodEnabled)};
        const Core::FRevision PrimitiveLayout{Cull ? Scene.GetStaticCasterLayoutRevision() : Core::FRevision{}};
        FCasterSignature& Cached{mCasterSignatures[MakeTileKey(Index)]};
        Cached.mLastFrame = mFrameNumber;

        if (!SelectLod && !Directional && Cached.mSceneCasters == mCasterRevision && Cached.mPrimitiveLayout == PrimitiveLayout && Cached.mViewProjection == Map.mViewProjection && Cached.mDynamicCastersOnly == Tile.mDynamicCastersOnly && Cached.mLodConfiguration == LodConfiguration && Cached.mPrepared == Cull && Cached.mLods.empty()) {
            Tile.mCasterSignature = Cached.mSignature;
            if (Cull && Cached.mCandidates.empty()) {
                Map.mAtlasRectangle.z = 0.0f;
            }
            return false;
        }

        const Renderer::FViewFrustum Frustum{Map.mViewProjection};
        const auto& Primitives{Scene.GetPrimitives()};
        Cached.mCandidates.clear();
        mNextCasterLods.clear();
        Uint64 Sum{};
        Uint64 Count{};
        auto Previous{Cached.mLods.begin()};

        // 깊이 패스와 같은 절두체 검사를 써서, 실제로 그려지는 캐스터 집합과 해시 대상이 같게 합니다.
        // 합은 순서와 무관하므로 장면 배열 순서가 바뀌어도(제거 시 swap) 해시가 같습니다.
        for (const Index_t Candidate : Candidates) {
            const FScenePrimitive& Primitive{Primitives[Candidate]};
            const auto& Proxy{*Primitive.mProxy};
            const bool Intersects{Directional ? Tile.mDirectionalCull->Intersects(Proxy.mBounds, Proxy.mCastFarShadow) : Frustum.Intersects(Proxy.mBounds)};
            if (!Intersects || !FScene::IsShadowDepthCaster(Primitive)) {
                continue;
            }

            if (Cull) {
                Cached.mCandidates.push_back(Candidate);
            }

            Uint64 LodSignature{};
            const Engine::EVertexFactoryType Factory{Proxy.GetVertexFactoryType()};
            if (SelectLod && (Factory == Engine::EVertexFactoryType::Skinned || Factory == Engine::EVertexFactoryType::SkinCached) && Proxy.mMesh != nullptr && Proxy.mMesh->GetLodCount() > 1) {
                while (Previous != Cached.mLods.end() && Previous->mPrimitive < Candidate) {
                    ++Previous;
                }

                const Asset::UStaticMesh* Mesh{Proxy.mMesh.Get()};
                const Index_t PreviousLod{Previous != Cached.mLods.end() && Previous->mPrimitive == Candidate && Previous->mId == Proxy.mId && Previous->mMesh == Mesh ? Previous->mLod : InvalidIndex};
                const Index_t Lod{SelectDynamicCasterLod(Primitive, *Mesh, Family, Map, Tile.mLightPosition, mTiles[Index].mResolution, mTiles[Index].mFace, PreviousLod)};
                mNextCasterLods.push_back({Candidate, Proxy.mId, Mesh, Lod});
                LodSignature = static_cast<Uint64>(Lod) + 1;
            }

            if (!Directional) {
                const Uint64 Identity{static_cast<Uint64>(Core::FGuidHash{}(Proxy.mId))};
                Sum += MixBits(Identity ^ MixBits(Renderer::FScene::GetShadowStateRevision(Primitive)) ^ MixBits(LodSignature));
                ++Count;
            }
        }

        Cached.mLods.swap(mNextCasterLods);
        Cached.mSceneCasters = mCasterRevision;
        Cached.mPrimitiveLayout = PrimitiveLayout;
        Cached.mViewProjection = Map.mViewProjection;
        Cached.mDynamicCastersOnly = Tile.mDynamicCastersOnly;
        Cached.mPrepared = Cull;
        Cached.mLodConfiguration = LodConfiguration;
        Cached.mSignature = Directional ? 0 : MixBits(Sum + MixBits(Count + 1)) ^ LodConfiguration;
        Tile.mCasterSignature = Cached.mSignature;

        if (Cull && Cached.mCandidates.empty()) {
            Map.mAtlasRectangle.z = 0.0f;
        }

        return true;
    }

    const Core::TArray<Index_t>* Renderer::FShadowResources::GetTileCasters(Index_t Index) const {
        if (Index >= mTileDepths.size()) {
            return nullptr;
        }

        if (mSettings.mCullEmptyDynamicFaces && mTileDepths[Index].mDynamicCastersOnly) {
            const auto Prepared{mCasterSignatures.find(MakeTileKey(Index))};
            if (Prepared != mCasterSignatures.end() && Prepared->second.mLastFrame == mFrameNumber && Prepared->second.mPrepared) {
                return &Prepared->second.mCandidates;
            }
        }

        if (mTileDepths[Index].mDirectionalCull.has_value()) {
            return nullptr;
        }

        const auto Found{mLightCasters.find(mTiles[Index].mLightId)};
        return Found != mLightCasters.end() && Found->second.mLastFrame == mFrameNumber ? &Found->second.mAll : nullptr;
    }

    /**
     * @brief 타일 캐시의 프레임을 진행하고 오래 쓰지 않은 항목을 제거합니다.
     */
    void Renderer::FShadowResources::BeginFrame() {
        mTileCache.BeginFrame();
        ++mFrameNumber;
    }

    const FDirectionalShadowCull* FShadowResources::GetDirectionalShadowCull(Index_t Index) const {
        const auto& Cull{mTileDepths[Index].mDirectionalCull};
        return Cull.has_value() ? &*Cull : nullptr;
    }

    bool FShadowResources::UsesDynamicCastersOnly(Index_t Index) const {
        return mTileDepths[Index].mDynamicCastersOnly;
    }

    void FShadowResources::BindDepth(ID3D11DeviceContext* Context, Index_t Index) const {
        mDepthBuffer.Update(Context, mTileDepths[Index].mDepthConstants);
        mDepthBuffer.Bind(Context, RenderCore::EShaderStage::Vertex, 4);
    }

    bool FShadowResources::UsesStaticCache(Index_t Index) const {
        return mTileDepths[Index].mSplitCasters;
    }

    bool FShadowResources::NeedsStaticRedraw(Index_t Index, Uint64 DepthShaderRevision) const {
        if (!mTileDepths[Index].mReuseStatic) {
            return true;
        }

        const FCascadeCache& Cached{mCascadeCache[Index - mDirectionalShadowStart]};

        return Cached.mDepthShaderRevision != DepthShaderRevision;
    }

    Renderer::FPassTarget FShadowResources::GetStaticTarget(ID3D11Device* Device, Index_t Index) {
        const Renderer::FShadowAtlasBlock& Block{mTileDepths[Index].mBlock};
        FCascadeCache& Cached{mCascadeCache[Index - mDirectionalShadowStart]};

        if (Cached.mDepth == nullptr || Cached.mDepth->GetSizeX() != Block.mSize) {
            auto Depth{CoreUObject::NewObject<Asset::UTexture2D>()};
            Cached.mValid = false;
            Cached.mDepth.reset();

            if (!Depth->Configure(Block.mSize, Block.mSize, Asset::ETextureFormat::D24S8, Asset::ETextureUsage::DepthStencil | Asset::ETextureUsage::ShaderResource) || !Depth->CreateResources(Device)) {
                return {};
            }

            Cached.mDepth = std::move(Depth);
        }

        // 아틀라스 타일과 같은 자리(블록 안 보호 여백 안쪽)에 그려 블록째로 복사합니다.
        Renderer::FPassTarget Target{GetTarget(Index)};
        Target.mDepth = Cached.mDepth->GetDepthStencilView();
        Target.mViewport.TopLeftX -= static_cast<float>(Block.mX);
        Target.mViewport.TopLeftY -= static_cast<float>(Block.mY);
        Target.mScissor = D3D11_RECT{static_cast<LONG>(Target.mViewport.TopLeftX), static_cast<LONG>(Target.mViewport.TopLeftY), static_cast<LONG>(Target.mViewport.TopLeftX + Target.mViewport.Width), static_cast<LONG>(Target.mViewport.TopLeftY + Target.mViewport.Height)};

        return Target;
    }

    void FShadowResources::CommitStaticCascade(Index_t Index, Uint64 DepthShaderRevision) {
        FCascadeCache& Cached{mCascadeCache[Index - mDirectionalShadowStart]};
        Cached.mValid = true;
        Cached.mLightId = mTiles[Index].mLightId;
        Cached.mViewProjection = mMaps[Index].mViewProjection;
        Cached.mDepthConstants = mTileDepths[Index].mDepthConstants;
        Cached.mStaticCasters = mStaticCasterRevision;
        Cached.mDepthShaderRevision = DepthShaderRevision;
    }

    ID3D11ShaderResourceView* FShadowResources::GetStaticDepth(Index_t Index) const {
        const FCascadeCache& Cached{mCascadeCache[Index - mDirectionalShadowStart]};

        return Cached.mDepth != nullptr ? Cached.mDepth->GetShaderResourceView() : nullptr;
    }

    void FShadowResources::UnbindDepth(ID3D11DeviceContext* Context) const {
        mDepthBuffer.Unbind(Context, RenderCore::EShaderStage::Vertex, 4);
    }

    Uint32 FShadowResources::GetDirectionalShadowStart() const {
        return mEnabled ? mDirectionalShadowStart : 0;
    }

    Uint32 FShadowResources::GetDirectionalShadowCount() const {
        return mEnabled ? mDirectionalShadowCount : 0;
    }

    const FVector& FShadowResources::GetDirectionalShadowDirection() const {
        return mDirectionalShadowDirection;
    }

    bool FShadowResources::HasTileDepth(Index_t Index) const {
        return mMaps[Index].mAtlasRectangle.z > 0.0f;
    }

    std::span<const FShadowDepthPass::FCasterLod> FShadowResources::GetTileCasterLods(Index_t Index) const {
        if (!mSettings.mDynamicCasterLod || !mTileDepths[Index].mDynamicCastersOnly) {
            return {};
        }

        const auto Found{mCasterSignatures.find(MakeTileKey(Index))};
        return Found != mCasterSignatures.end() && Found->second.mLastFrame == mFrameNumber ? std::span<const FShadowDepthPass::FCasterLod>{Found->second.mLods} : std::span<const FShadowDepthPass::FCasterLod>{};
    }

    /**
     * @brief 그림자 맵 하나의 깊이 내용을 결정하는 현재 입력 스탬프를 만듭니다.
     */
    Renderer::FShadowTileStamp Renderer::FShadowResources::MakeTileStamp(Index_t Index, Uint64 DepthShaderRevision, Uint64 LandscapeLods) const {
        const FTileDepth& Tile{mTileDepths[Index]};

        return {Tile.mBlock, mMaps[Index].mViewProjection, Tile.mCasterSignature, DepthShaderRevision, Tile.mBiasPreset, Tile.mSlopeBiasPreset, LandscapeLods};
    }

    /**
     * @brief 타일 절두체에 든 지형 캐스터의 그림자 리비전만 섞어, 다른 곳의 지형 LOD 변화로 캐시가 버려지지 않게 합니다.
     */
    Uint64 Renderer::FShadowResources::GetTileLandscapeSignature(Index_t Index, const Renderer::FScene& Scene, const Renderer::FLandscapeViewLods& LandscapeLods) const {
        if (Index >= mTileDepths.size() || mTileDepths[Index].mDirectionalCull.has_value() || LandscapeLods.mShadowStates == nullptr) {
            return 0;
        }

        const auto Found{mLightCasters.find(mTiles[Index].mLightId)};

        if (Found == mLightCasters.end() || Found->second.mLastFrame != mFrameNumber) {
            return 0;
        }

        const auto& Primitives{Scene.GetPrimitives()};
        const Renderer::FViewFrustum Frustum{mMaps[Index].mViewProjection};
        Uint64 Sum{};
        Uint64 Count{};

        // 캐스터 서명과 같은 절두체 검사를 써서, 깊이 패스가 실제로 그리는 지형만 섞습니다.
        for (const Index_t Candidate : Found->second.mLandscape) {
            const Engine::FPrimitiveSceneProxy& Proxy{*Primitives[Candidate].mProxy};

            if (!Frustum.Intersects(Proxy.mBounds)) {
                continue;
            }

            const auto State{LandscapeLods.mShadowStates->find(Proxy.mId)};
            const Uint64 Revision{State != LandscapeLods.mShadowStates->end() ? State->second.mRevision.GetValue() : 0};
            Sum += MixBits(static_cast<Uint64>(Core::FGuidHash{}(Proxy.mId)) ^ MixBits(Revision));
            ++Count;
        }

        return MixBits(Sum + MixBits(Count + 1));
    }

    /**
     * @brief 아틀라스 타일이 이미 같은 입력으로 그려져 있는지 검사합니다.
     */
    bool Renderer::FShadowResources::IsTileCurrent(Index_t Index, const Renderer::FShadowTileStamp& Stamp) {
        if (mTileDepths[Index].mDirectionalCull.has_value()) {
            return false;
        }

        return mSettings.mCacheWholeSceneShadows && mTileCache.Find(MakeTileKey(Index), Stamp) != nullptr;
    }

    /**
     * @brief 타일을 다시 그리는 데 성공했음을 기록하고, 같은 아틀라스 영역을 덮어쓰인 다른 항목을 무효화합니다.
     */
    void Renderer::FShadowResources::CommitTile(Index_t Index, const Renderer::FShadowTileStamp& Stamp) {
        const Renderer::FShadowAtlasBlock& Block{Stamp.mBlock};
        mTileCache.InvalidateIf([&Block](const Renderer::FShadowTileKey&, const Renderer::FShadowTileStamp& Cached) {
            return Cached.mBlock.Overlaps(Block);
        });
        // 방향광 캐스케이드는 매 프레임 아틀라스에 다시 쓰므로 타일 캐시에 넣지 않습니다.
        if (!mTileDepths[Index].mDirectionalCull.has_value()) {
            mTileCache.Commit(MakeTileKey(Index), Stamp, {});
        }

        mPreviewDirty = true;
    }

    /**
     * @brief 그림자 맵 하나의 타일을 지울 아틀라스 영역을 반환합니다.
     */
    Renderer::FPassTarget Renderer::FShadowResources::GetClearTarget(Index_t Index) const {
        const Renderer::FShadowAtlasBlock& Block{mTileDepths[Index].mBlock};
        Renderer::FPassTarget Target{};
        Target.mDepth = mAtlas->GetDepthStencilView();
        Target.mViewport = {static_cast<float>(Block.mX), static_cast<float>(Block.mY), static_cast<float>(Block.mSize), static_cast<float>(Block.mSize), 0.0f, 1.0f};
        Target.mScissor = D3D11_RECT{static_cast<LONG>(Block.mX), static_cast<LONG>(Block.mY), static_cast<LONG>(Block.mX + Block.mSize), static_cast<LONG>(Block.mY + Block.mSize)};

        return Target;
    }

    /**
     * @brief 그림자 맵 하나를 타일 캐시에서 구분하는 키를 만듭니다.
     */
    Renderer::FShadowTileKey Renderer::FShadowResources::MakeTileKey(Index_t Index) const {
        return {mSceneIdentity, mTiles[Index].mLightId, mTiles[Index].mFace};
    }

    /**
     * @brief 깊이 패스가 끝난 아틀라스로 장면 패스의 그림자 샘플링을 활성화합니다.
     */
    void Renderer::FShadowResources::Finish(ID3D11DeviceContext* Context, const Engine::FSceneViewFamily& Family) {
        if (mMaps.empty()) {
            return;
        }

        Context->OMSetRenderTargets(0, nullptr, nullptr);

        const Core::TStaticArray<FVector4, 3> ViewData{{{Family.mView.mLocation, 0.0f}, {Family.mView.mForward, 0.0f}, {static_cast<float>(mSettings.mFilter), static_cast<float>(mSettings.mPCFSize / 2), mSettings.mPCSSMaxFilterTexels, 0.0f}}};

        mViewBuffer.Update(Context, ViewData);
        mEnabled = true;
    }

    /**
     * @brief Prepare가 구성한 그림자 맵 목록을 반환합니다.
     */
    std::span<const Renderer::FGpuShadow> Renderer::FShadowResources::GetMaps() const {
        return mMaps;
    }

    /**
     * @brief 그림자 맵 하나의 깊이를 기록할 아틀라스 타일 타깃을 반환합니다.
     */
    Renderer::FPassTarget Renderer::FShadowResources::GetTarget(Index_t Index) const {
        const FVector4& Rectangle{mMaps[Index].mAtlasRectangle};
        Renderer::FPassTarget Target{};
        Target.mDepth = mAtlas->GetDepthStencilView();
        Target.mViewport = {Rectangle.x * mAtlasSize, Rectangle.y * mAtlasSize, Rectangle.z * mAtlasSize, Rectangle.w * mAtlasSize, 0.0f, 1.0f};
        Target.mScissor = D3D11_RECT{static_cast<LONG>(Target.mViewport.TopLeftX), static_cast<LONG>(Target.mViewport.TopLeftY), static_cast<LONG>(Target.mViewport.TopLeftX + Target.mViewport.Width), static_cast<LONG>(Target.mViewport.TopLeftY + Target.mViewport.Height)};

        return Target;
    }

    /**
     * @brief 깊이 아틀라스를 색상 미리보기 텍스처로 변환합니다.
     */
    void Renderer::FShadowResources::RenderPreview(ID3D11DeviceContext* Context) {
        ID3D11RenderTargetView* Target{mPreview->GetRenderTargetView()};

        Context->OMSetRenderTargets(1, &Target, nullptr);
        Context->OMSetDepthStencilState(mPreviewDepthState.Get(), 0);

        const D3D11_VIEWPORT Viewport{0.0f, 0.0f, 2048.0f, 2048.0f, 0.0f, 1.0f};
        const D3D11_RECT Scissor{0, 0, 2048, 2048};

        Context->RSSetViewports(1, &Viewport);
        Context->RSSetScissorRects(1, &Scissor);
        Context->RSSetState(nullptr);
        Context->IASetInputLayout(nullptr);
        Context->VSSetShader(mPreviewVertexShader.Get(), nullptr, 0);
        Context->PSSetShader(mPreviewPixelShader.Get(), nullptr, 0);

        ID3D11ShaderResourceView* Atlas{mAtlas->GetShaderResourceView()};

        Context->PSSetShaderResources(5, 1, &Atlas);
        Context->Draw(3, 0);

        ID3D11ShaderResourceView* Empty{};

        Context->PSSetShaderResources(5, 1, &Empty);
        Context->OMSetRenderTargets(0, nullptr, nullptr);
    }

    /**
     * @brief 그림자 아틀라스와 샘플링 정보의 셰이더 바인딩을 설정합니다.
     */
    void Renderer::FShadowResources::Bind(ID3D11DeviceContext* Context) const {
        ID3D11ShaderResourceView* Atlas{mEnabled ? mAtlas->GetShaderResourceView() : nullptr};

        Context->PSSetShaderResources(5, 1, &Atlas);

        if (mEnabled) {
            mShadowBuffer.Bind(Context, RenderCore::EShaderStage::Pixel, 6);
        } else {
            mShadowBuffer.Unbind(Context, RenderCore::EShaderStage::Pixel, 6);
        }

        ID3D11SamplerState* Sampler{mSampler.Get()};

        Context->PSSetSamplers(1, 1, &Sampler);
        Context->VSSetSamplers(1, 1, &Sampler);
        mViewBuffer.Bind(Context, RenderCore::EShaderStage::Pixel, 4);
    }

    /**
     * @brief 그림자 아틀라스와 샘플링 정보의 셰이더 바인딩을 해제합니다.
     */
    void Renderer::FShadowResources::Unbind(ID3D11DeviceContext* Context) const {
        ID3D11ShaderResourceView* Empty{};

        Context->PSSetShaderResources(5, 1, &Empty);
        mShadowBuffer.Unbind(Context, RenderCore::EShaderStage::Pixel, 6);
    }

    /**
     * @brief 원본 광원별 그림자 맵 구간을 반환합니다.
     */
    const Core::TArray<Core::TStaticArray<Uint32, 2>>& Renderer::FShadowResources::GetLightRanges() const {
        return mLightRanges;
    }

    /**
     * @brief 현재 그림자 아틀라스의 미리보기와 타일 정보를 반환합니다.
     */
    RenderCore::FShadowAtlasView Renderer::FShadowResources::GetView() {
        mPreviewRequested = mPreviewRequested || mEnabled;

        RenderCore::FShadowAtlasView View{mEnabled && mPreview != nullptr ? mPreview->GetShaderResourceView() : nullptr, mAtlasSize, {}, mEnabled ? mAtlas->GetShaderResourceView() : nullptr};
        View.mTiles.reserve(mTiles.size());

        for (Index_t Index{}; Index < mTiles.size(); ++Index) {
            if (HasTileDepth(Index)) {
                View.mTiles.push_back(mTiles[Index]);
            }
        }

        return View;
    }

    /**
     * @brief 요청된 그림자 아틀라스 미리보기를 현재 깊이 자원에서 갱신합니다.
     */
    void Renderer::FShadowResources::UpdatePreview(ID3D11DeviceContext* Context) {
        if (mPreviewRequested && mPreviewDirty && mPreview != nullptr) {
            RenderPreview(Context);

            mPreviewDirty = false;
        }

        mPreviewRequested = false;
    }

}
