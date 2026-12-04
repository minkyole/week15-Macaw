#pragma once

#include "Core/Types.h"

namespace Engine {

    enum class ENetMode : Uint8 {
        Standalone,
        DedicatedServer,
        Client,
        ListenServer
    };

}
