#pragma once

#include "Engine/Component/ULightComponent.h"
#include "ULocalLightComponent.generated.h"

namespace Engine {

    UCLASS(NoFactory)
    class ULocalLightComponent : public Engine::ULightComponent {
        GENERATED_BODY()

    public:
        ULocalLightComponent();
        ~ULocalLightComponent() override;

    public:
        Engine::FLightSceneProxy CreateLightProxy() const override;

        Core::FLength GetAttenuationRadius() const;
        bool SetAttenuationRadius(Core::FLength AttenuationRadius);

    private:
        UPROPERTY(Edit, Serialize, Category = "Light", Getter = GetAttenuationRadius, Setter = SetAttenuationRadius)
        Core::FLength mAttenuationRadius{};
    };

}
