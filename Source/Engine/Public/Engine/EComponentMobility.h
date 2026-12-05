#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/Types.h"
#include "EComponentMobility.generated.h"

namespace Engine {

    UENUM()
    enum class EComponentMobility : Uint8 {
        Static,
        Stationary,
        Movable
    };

}
