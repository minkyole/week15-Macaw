#pragma once

#include "Engine/AActor.h"
#include "ARectLightActor.generated.h"

namespace Engine {

    class URectLightComponent;

    UCLASS()
    class ARectLightActor final : public Engine::AActor {
        GENERATED_BODY()

    public:
        ARectLightActor();
        ~ARectLightActor() override;

    public:
        bool InitializeDefaultComponents() override;
        Engine::URectLightComponent* GetLightComponent() const;
    };

}
