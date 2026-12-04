#pragma once

#include "Engine/APlayerController.h"
#include "ALocalNetworkPlayerController.generated.h"

namespace Game {

    UCLASS()
    class ALocalNetworkPlayerController final : public Engine::APlayerController {
        GENERATED_BODY()

    public:
        ALocalNetworkPlayerController();
    };

}
