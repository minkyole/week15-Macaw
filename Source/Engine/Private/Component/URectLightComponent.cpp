#include "Engine/Component/URectLightComponent.h"
#include "Core/Literals/UnitLiterals.h"

#include <cmath>
#include <numbers>

using namespace Core::Literals;

namespace Engine {

    URectLightComponent::URectLightComponent()
		: mSourceWidth{0.64_m},
		  mSourceHeight{0.64_m},
		  mBarnDoorAngle{90_deg},
		  mBarnDoorLength{0.2_m} {
    }

    URectLightComponent::~URectLightComponent() = default;

    Engine::FLightSceneProxy URectLightComponent::CreateLightProxy() const {
        Engine::FLightSceneProxy Proxy{Engine::ULocalLightComponent::CreateLightProxy()};
        Proxy.mType = Engine::ELightType::Rect;
        Proxy.mRectRight = GetTransform().mRotation.RightVector();
        Proxy.mSourceWidth = mSourceWidth;
        Proxy.mSourceHeight = mSourceHeight;
        Proxy.mBarnDoorAngle = mBarnDoorAngle;
        Proxy.mBarnDoorLength = mBarnDoorLength;
        Proxy.mSpecularScale = mSpecularScale;

        if (Proxy.mShadowSourceRadius <= 0_m) {
            const float AreaRadius{std::sqrt(mSourceWidth.GetBase() * mSourceHeight.GetBase() / std::numbers::pi_v<float>)};
            Proxy.mShadowSourceRadius = Core::FLength::FromBase(AreaRadius);
        }

        return Proxy;
    }

    Core::FLength URectLightComponent::GetSourceWidth() const {
        return mSourceWidth;
    }

    bool URectLightComponent::SetSourceWidth(Core::FLength Width) {
        if (!Width.IsFinite() || Width < 0.01_m) {
            return false;
        }

        mSourceWidth = Width;
        SynchronizeLight();

        return true;
    }

    Core::FLength URectLightComponent::GetSourceHeight() const {
        return mSourceHeight;
    }

    bool URectLightComponent::SetSourceHeight(Core::FLength Height) {
        if (!Height.IsFinite() || Height < 0.01_m) {
            return false;
        }

        mSourceHeight = Height;
        SynchronizeLight();

        return true;
    }

    Core::FAngle URectLightComponent::GetBarnDoorAngle() const {
        return mBarnDoorAngle;
    }

    bool URectLightComponent::SetBarnDoorAngle(Core::FAngle Angle) {
        if (!Angle.IsFinite() || Angle < 0_deg || Angle > 90_deg) {
            return false;
        }

        mBarnDoorAngle = Angle;
        SynchronizeLight();

        return true;
    }

    Core::FLength URectLightComponent::GetBarnDoorLength() const {
        return mBarnDoorLength;
    }

    bool URectLightComponent::SetBarnDoorLength(Core::FLength Length) {
        if (!Length.IsFinite() || Length < 0_m) {
            return false;
        }

        mBarnDoorLength = Length;
        SynchronizeLight();

        return true;
    }

    float URectLightComponent::GetSpecularScale() const {
        return mSpecularScale;
    }

    bool URectLightComponent::SetSpecularScale(float Scale) {
        if (!std::isfinite(Scale) || Scale < 0.0f || Scale > 1.0f) {
            return false;
        }

        mSpecularScale = Scale;
        SynchronizeLight();

        return true;
    }

}
