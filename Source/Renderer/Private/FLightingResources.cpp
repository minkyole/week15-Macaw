/**
 * @file FLightingResources.cpp
 * @brief 타일별 광원 목록과 조명 상수를 GPU에 업로드하고 바인딩합니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "FLightingResources.h"
#include "FScene.h"
#include "Core/Math.h"
#include "Core/Literals.h"
#include "Core/Stats.h"
#include "Engine/FStaticLightmap.h"

#include <algorithm>

using namespace Core::Literals;

namespace Renderer {

    /**
     * @brief 타일 광원 컬링에 사용할 컴퓨트 셰이더를 생성합니다.
     */
    bool FLightingResources::CreateShaders(ID3D11Device* Device, std::span<const Uint8> ComputeCode) {
        return mCulling.CreateShaders(Device, ComputeCode);
    }

    /**
     * @brief 필요하면 구조화 버퍼를 확장하고 원소 데이터를 업로드합니다.
     */
    bool FLightingResources::UploadLights(ID3D11Device* Device, ID3D11DeviceContext* Context) {
        static_assert(sizeof(Renderer::FGpuLight) == 112);

        Core::FString Error{};

        // 광원이 없어도 셰이더가 읽을 뷰가 있어야 하므로 최소 한 칸을 확보합니다.
        if (!mLightBuffer.Reserve(Device, std::max<Uint64>(mLights.size(), 1), Error)) {
            return false;
        }

        return mLights.empty() || mLightBuffer.Upload(Context, mLights, Error);
    }

    /**
     * @brief 현재 뷰의 타일 광원 목록과 카메라 상수를 GPU에 업로드합니다.
     */
    bool FLightingResources::Upload(ID3D11Device* Device, ID3D11DeviceContext* Context, const Renderer::FScene& Scene, const Engine::FSceneView& View, std::span<const Core::TStaticArray<Uint32, 2>> ShadowRanges) {
        static Core::FStat PrepareTime{"render", "GPU light culling submission CPU", Core::EStatUnit::Milliseconds};
        static Core::FStat SubmittedLights{"render", "Input lights (sum of views)"};
        const Core::FScopedStatTimer StatTimer{PrepareTime};
        const auto& Lights{Scene.GetLights()};
        const auto* Lightmap{Scene.GetStaticLightmap()};

        SubmittedLights.Add(static_cast<double>(Lights.size()));
        Unbind(Context);
        mLights.clear();
        mLights.reserve(Lights.size());
        FVector AmbientRadiance{};

        for (Index_t Index{}; Index < Lights.size(); ++Index) {
            const Engine::FLightSceneProxy& Light{Lights[Index]};

            if (!Light.mVisible || Light.mIntensity <= 0.0f) {
                continue;
            }

            if (Light.mType == Engine::ELightType::Ambient) {
                AmbientRadiance += FVector{Light.mColor.x, Light.mColor.y, Light.mColor.z} * Light.mIntensity;
                continue;
            }

            const float SourceAngularRadius{Light.mType == Engine::ELightType::Directional ? Light.mShadowSourceAngle.GetBase() : 0.0f};
            mLights.push_back({{Light.mPosition, Light.mAttenuationRadius.GetBase()}, {Light.mDirection, static_cast<float>(Light.mType)}, {Light.mColor.x, Light.mColor.y, Light.mColor.z, Light.mIntensity}, {Light.mLightFalloffExponent, Core::Math::Cos(Light.mInnerConeAngle), Core::Math::Cos(Light.mOuterConeAngle), SourceAngularRadius}});

            if (Light.mType == Engine::ELightType::Rect) {
                const float BarnLength{Light.mBarnDoorLength.GetBase()};
                mLights.back().mRectRightAndHalfWidth = {Light.mRectRight, Light.mSourceWidth.GetBase() * 0.5f};
                mLights.back().mRectHalfHeightBarnAndSpecular = {Light.mSourceHeight.GetBase() * 0.5f, std::max(0.0f, Core::Math::Cos(Light.mBarnDoorAngle)) * BarnLength, Core::Math::Sin(Light.mBarnDoorAngle) * BarnLength, Light.mSpecularScale};
            }

            if (Index < ShadowRanges.size()) {
                mLights.back().mShadowInfo = {static_cast<float>(ShadowRanges[Index][0]), static_cast<float>(ShadowRanges[Index][1]), 0.0f, 0.0f};
            }
            mLights.back().mShadowInfo.z = Lightmap != nullptr && Lightmap->MatchesLight(Light) ? 1.0f : 0.0f;
            mLights.back().mShadowInfo.w = static_cast<float>(Scene.GetStaticLocalShadowIndex(Light));
        }

        if (!UploadLights(Device, Context)) {
            return false;
        }

        const Uint32 Count{static_cast<Uint32>(mLights.size())};
        const Uint32 Columns{(static_cast<Uint32>(std::max(View.mSize.x, 1.0f)) + 15) / 16};
        const Uint32 Rows{(static_cast<Uint32>(std::max(View.mSize.y, 1.0f)) + 15) / 16};

        mUseGlobalLights = Count == 0 || !mCulling.Dispatch(Device, Context, mLightBuffer, View, Count);

        const Renderer::FLightingConstants Constants{{View.mLocation, static_cast<float>(Count)}, {Columns, Rows, 16, Count | (mUseGlobalLights ? 0x80000000u : 0u)}, {AmbientRadiance, 0.0f}};

        Core::FString Error{};

        if (!mConstants.Create(Device, Error)) {
            return false;
        }

        mConstants.Update(Context, Constants);
        Bind(Context);

        return true;
    }

    /**
     * @brief 타일 조명 버퍼와 상수의 셰이더 바인딩을 설정합니다.
     */
    void FLightingResources::Bind(ID3D11DeviceContext* Context) const {
        const RenderCore::EShaderStage Stages{RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel};

        mLightBuffer.Bind(Context, Stages, 2);

        if (mUseGlobalLights) {
            mCulling.Unbind(Context, Stages, 3);
        } else {
            mCulling.Bind(Context, Stages, 3);
        }

        mConstants.Bind(Context, Stages, 3);
    }

    /**
     * @brief 타일 조명 버퍼와 상수의 셰이더 바인딩을 해제합니다.
     */
    void FLightingResources::Unbind(ID3D11DeviceContext* Context) const {
        const RenderCore::EShaderStage Stages{RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel};

        mLightBuffer.Unbind(Context, Stages, 2);
        mCulling.Unbind(Context, Stages, 3);
    }

}
