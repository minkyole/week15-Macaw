#pragma once

#include "Core/Math/FTransform.h"
#include "Engine/EMovementMode.h"

namespace Engine {

    struct FCharacterMoveState {
        FTransform mTransform{};
        FVector mVelocity{};
        FVector mFloorNormal{0.0f, 0.0f, 1.0f};
        Engine::EMovementMode mMovementMode{Engine::EMovementMode::None};
    };

}
