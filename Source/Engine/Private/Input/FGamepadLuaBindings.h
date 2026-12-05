#pragma once
#include "Core/Input.h"
#include <sol/sol.hpp>
#include <functional>

namespace Engine {
    /** @brief 기기와 무관한 패드 버튼 enum을 Lua 전역에 등록합니다. */
    void RegisterGamepadButtons(sol::state_view Lua);
    /** @brief 소유 플레이어의 프레임 입력만 읽는 패드 API를 연결합니다. Index는 0부터 시작합니다. */
    void BindGamepadInput(sol::table& Table, const Core::FInput& FrameInput, std::function<bool()> CanRead);
}
