#pragma once
#include "Core/Input.h"
#include <utility>
namespace Engine {
    /** @brief C++ 캐릭터/네트워크 컨트롤러가 사용할 첫 번째 연결 패드의 게임 경로 상태입니다. */
    inline auto ReadPlayerGamepad(const Core::FInput& Input) {
        for (Index_t Index = 0; Index < Core::FInput::MaxGamepads; ++Index)
            if (Input.IsGamepadConnected(Index)) return std::pair{Index, Input.GetGamepadState(Index, Core::EInputRoute::Game)};
        return std::pair{Core::FInput::MaxGamepads, Core::FGamepadState{}};
    }
}
