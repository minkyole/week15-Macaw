#pragma once

#include "Core/Types.h"

#include <string_view>

namespace Engine {
    class FProject;
}

namespace Game {

    inline constexpr std::string_view NetProtocolVersion{"MACAW/1"};

    Core::FString DescribeNetMap(const Engine::FProject& Project, const Core::FString& Scene, Core::FString& Error);

}
