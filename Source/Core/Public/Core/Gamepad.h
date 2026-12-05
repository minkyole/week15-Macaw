/** @file Gamepad.h
 * @brief SDL 등 플랫폼 라이브러리에 의존하지 않는 공통 게임패드 형식입니다.
 * @ingroup Core
 */
#pragma once
#include "Core/Types.h"
#include "Core/Math/FVector2.h"

namespace Core {
    /** @brief 기기 표기와 무관한 버튼의 위치·용도입니다. South는 Xbox A / PS Cross입니다. */
    enum class EGamepadButton : Uint8 {
        South, East, West, North, Back, Guide, Start, LeftStick, RightStick,
        LeftShoulder, RightShoulder, DpadUp, DpadDown, DpadLeft, DpadRight,
        Misc1, RightPaddle1, LeftPaddle1, RightPaddle2, LeftPaddle2, Touchpad,
        Misc2, Misc3, Misc4, Misc5, Misc6, Count
    };

    /** @brief 버튼 안내 등에 사용할 패드 제품군입니다. */
    enum class EGamepadType : Uint8 { Unknown, Xbox, PlayStation, Nintendo };

    /** @brief 버튼을 비트 마스크로 변환합니다. 잘못된 값은 0입니다. */
    constexpr Uint32 GamepadButtonMask(EGamepadButton Button) {
        return Button < EGamepadButton::Count ? Uint32{1} << static_cast<Uint8>(Button) : 0;
    }

    /** @brief 스틱은 [-1,1], 위쪽이 +Y이고 트리거는 [0,1]입니다. DeviceId는 재연결 시 바뀔 수 있습니다. */
    struct FGamepadState {
        Uint32 DeviceId{};
        bool Connected{};
        EGamepadType Type{};
        FString Name{};
        std::uint16_t Vendor{};
        std::uint16_t Product{};
        Uint32 Buttons{};
        FVector2 LeftStick{};
        FVector2 RightStick{};
        float LeftTrigger{};
        float RightTrigger{};
    };
}
