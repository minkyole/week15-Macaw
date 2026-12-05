#include "Engine/ARectLightActor.h"
#include "Engine/Component/URectLightComponent.h"
#include "CoreUObject/Reflection/NewObject.h"

namespace Engine {

    ARectLightActor::ARectLightActor() = default;

    ARectLightActor::~ARectLightActor() = default;

    bool ARectLightActor::InitializeDefaultComponents() {
        if (!GetComponents().empty()) {
            return false;
        }

        auto Component{CoreUObject::NewObject<Engine::URectLightComponent>()};
        Component->SetName("RectLightComponent");

        return AddComponent(std::move(Component));
    }

    Engine::URectLightComponent* ARectLightActor::GetLightComponent() const {
        return static_cast<Engine::URectLightComponent*>(FindDefaultComponent(Engine::URectLightComponent::StaticClass(), Core::FName{"RectLightComponent"}));
    }

}
