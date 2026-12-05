/** @file FSdlGamepadInput.h
 * @brief Win32 창과 독립적으로 SDL 게임패드 서브시스템의 수명을 관리합니다.
 * @ingroup Platform
 */
#pragma once
#include "Core/Input.h"
#include <SDL3/SDL_gamepad.h>
#include <array>

namespace Platform {
    /** @brief 메인 스레드에서 초기화·갱신·종료하는 패드 백엔드입니다. SDL Video는 초기화하지 않습니다. */
    class FSdlGamepadInput final {
    public:
        FSdlGamepadInput() = default;
        ~FSdlGamepadInput();
        FSdlGamepadInput(const FSdlGamepadInput&) = delete;
        FSdlGamepadInput& operator=(const FSdlGamepadInput&) = delete;
        /** @brief SDL 게임패드만 초기화합니다. 실패해도 키보드·마우스는 계속 사용할 수 있습니다. */
        bool Initialize();
        /** @brief 장치 연결·해제와 축·버튼 상태를 현재 입력 프레임에 반영합니다. */
        void Poll(Core::FInput& Input);
        /** @brief 소유한 패드와 SDL 서브시스템 참조를 해제합니다. */
        void Shutdown();
        /** @brief 지원 기기에만 진동을 요청합니다. 강도는 [0,1], 시간은 밀리초입니다. */
        bool Rumble(Index_t Index, float Low, float High, Uint32 Milliseconds);
    private:
        void RefreshDevices(Core::FInput& Input);
        struct FDevice { SDL_Gamepad* Handle{}; SDL_JoystickID Id{}; bool Rumbling{}; };
        std::array<FDevice, Core::FInput::MaxGamepads> mDevices{};
        bool mInitialized{};
    };
}
