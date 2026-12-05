#include "Engine/Component/ULocalLightComponent.h"
#include "Core/Literals/UnitLiterals.h"

using namespace Core::Literals;

namespace Engine {

    ULocalLightComponent::ULocalLightComponent()
		: mAttenuationRadius{10_m} {
    }

    ULocalLightComponent::~ULocalLightComponent() = default;

    Engine::FLightSceneProxy ULocalLightComponent::CreateLightProxy() const {
        Engine::FLightSceneProxy Proxy{Engine::ULightComponent::CreateLightProxy()};
        Proxy.mAttenuationRadius = mAttenuationRadius;

        return Proxy;
    }

    Core::FLength ULocalLightComponent::GetAttenuationRadius() const {
        return mAttenuationRadius;
    }

    bool ULocalLightComponent::SetAttenuationRadius(Core::FLength AttenuationRadius) {
        if (!AttenuationRadius.IsFinite() || AttenuationRadius <= Core::FLength{}) {
            return false;
        }

        mAttenuationRadius = AttenuationRadius;
        SynchronizeLight();

        return true;
    }

}
