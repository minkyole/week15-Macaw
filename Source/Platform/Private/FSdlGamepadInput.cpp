/** @file FSdlGamepadInput.cpp
 * @brief SDL3의 Xbox·PlayStation 등 패드를 엔진 공통 입력으로 변환합니다.
 * @ingroup Platform
 */
#include "FSdlGamepadInput.h"
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <algorithm>
#include <cmath>

namespace Platform {
    namespace {
        // SDL의 버튼 순서에 의존하지 않고 공통 위치 이름으로 명시적으로 변환합니다.
        constexpr SDL_GamepadButton Buttons[] = {
            SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
            SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_GUIDE, SDL_GAMEPAD_BUTTON_START,
            SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
            SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
            SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
            SDL_GAMEPAD_BUTTON_MISC1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,
            SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, SDL_GAMEPAD_BUTTON_TOUCHPAD,
            SDL_GAMEPAD_BUTTON_MISC2, SDL_GAMEPAD_BUTTON_MISC3, SDL_GAMEPAD_BUTTON_MISC4, SDL_GAMEPAD_BUTTON_MISC5, SDL_GAMEPAD_BUTTON_MISC6
        };
        static_assert(std::size(Buttons) == static_cast<Index_t>(Core::EGamepadButton::Count));
        float SignedAxis(Sint16 Value) { return Value < 0 ? Value / 32768.0f : Value / 32767.0f; }
        FVector2 Stick(SDL_Gamepad* Pad, SDL_GamepadAxis X, SDL_GamepadAxis Y) {
            const float Horizontal = SignedAxis(SDL_GetGamepadAxis(Pad, X));
            const float Vertical = -SignedAxis(SDL_GetGamepadAxis(Pad, Y));
            const float Length = std::sqrt(Horizontal * Horizontal + Vertical * Vertical);
            constexpr float DeadZone = 0.15f;
            if (Length <= DeadZone) return {};
            const float Scale = (std::min(Length, 1.0f) - DeadZone) / ((1.0f - DeadZone) * Length);
            return {Horizontal * Scale, Vertical * Scale};
        }
        float Trigger(SDL_Gamepad* Pad, SDL_GamepadAxis Axis) {
            const float Value = std::max(0.0f, SDL_GetGamepadAxis(Pad, Axis) / 32767.0f);
            constexpr float DeadZone = 0.05f;
            return Value <= DeadZone ? 0 : (Value - DeadZone) / (1.0f - DeadZone);
        }
        Core::EGamepadType Type(SDL_Gamepad* Pad) {
            switch (SDL_GetGamepadType(Pad)) {
            case SDL_GAMEPAD_TYPE_XBOX360: case SDL_GAMEPAD_TYPE_XBOXONE: return Core::EGamepadType::Xbox;
            case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return Core::EGamepadType::PlayStation;
            case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
            case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
                return Core::EGamepadType::Nintendo;
            default: return Core::EGamepadType::Unknown;
            }
        }
    }

    FSdlGamepadInput::~FSdlGamepadInput() { Shutdown(); }
    bool FSdlGamepadInput::Initialize() {
        if (mInitialized) return true;
        // Win32가 창 포커스를 소유하므로 SDL은 항상 물리 상태를 수집하고 FInput에서 전달을 차단합니다.
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        mInitialized = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        return mInitialized;
    }
    void FSdlGamepadInput::RefreshDevices(Core::FInput& Input) {
        for (Index_t Slot = 0; Slot < mDevices.size(); ++Slot) {
            auto& Device = mDevices[Slot];
            if (Device.Handle && !SDL_GamepadConnected(Device.Handle)) {
                SDL_CloseGamepad(Device.Handle);
                Device = {};
                Input.SetGamepadState(Slot, {});
            }
        }
        int Count{};
        SDL_JoystickID* Ids = SDL_GetGamepads(&Count);
        if (!Ids) return;
        for (int Index = 0; Index < Count; ++Index) {
            if (std::any_of(mDevices.begin(), mDevices.end(), [&](const auto& Device) { return Device.Id == Ids[Index]; })) continue;
            const auto Free = std::find_if(mDevices.begin(), mDevices.end(), [](const auto& Device) { return !Device.Handle; });
            if (Free == mDevices.end()) break;
            if (auto* Pad = SDL_OpenGamepad(Ids[Index])) *Free = {Pad, Ids[Index], false};
        }
        SDL_free(Ids);
    }
    void FSdlGamepadInput::Poll(Core::FInput& Input) {
        if (!mInitialized) return;
        // 이 백엔드는 SDL 게임패드/이벤트 서브시스템만 사용합니다. Win32 창은 기존 루프가 처리합니다.
        SDL_Event Event;
        while (SDL_PollEvent(&Event)) {}
        RefreshDevices(Input);
        for (Index_t Slot = 0; Slot < mDevices.size(); ++Slot) {
            auto& Device = mDevices[Slot];
            if (!Device.Handle) continue;
            Core::FGamepadState State;
            State.Connected = true;
            State.DeviceId = Device.Id;
            State.Type = Type(Device.Handle);
            if (const char* Name = SDL_GetGamepadName(Device.Handle)) State.Name = Name;
            State.Vendor = SDL_GetGamepadVendor(Device.Handle);
            State.Product = SDL_GetGamepadProduct(Device.Handle);
            for (Index_t Button = 0; Button < std::size(Buttons); ++Button)
                if (SDL_GetGamepadButton(Device.Handle, Buttons[Button])) State.Buttons |= Uint32{1} << Button;
            State.LeftStick = Stick(Device.Handle, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY);
            State.RightStick = Stick(Device.Handle, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY);
            State.LeftTrigger = Trigger(Device.Handle, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
            State.RightTrigger = Trigger(Device.Handle, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
            Input.SetGamepadState(Slot, State);
            if (Device.Rumbling && !Input.IsGameInputEnabled()) {
                SDL_RumbleGamepad(Device.Handle, 0, 0, 0);
                Device.Rumbling = false;
            }
        }
    }
    void FSdlGamepadInput::Shutdown() {
        for (auto& Device : mDevices) {
            if (Device.Handle) {
                SDL_RumbleGamepad(Device.Handle, 0, 0, 0);
                SDL_CloseGamepad(Device.Handle);
            }
            Device = {};
        }
        if (mInitialized) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        mInitialized = false;
    }
    bool FSdlGamepadInput::Rumble(Index_t Index, float Low, float High, Uint32 Milliseconds) {
        if (Index >= mDevices.size() || !mDevices[Index].Handle || !std::isfinite(Low) || !std::isfinite(High)) return false;
        const auto Strength = [](float Value) { return static_cast<std::uint16_t>(std::clamp(Value, 0.0f, 1.0f) * 65535.0f); };
        auto& Device = mDevices[Index];
        const bool Result = SDL_RumbleGamepad(Device.Handle, Strength(Low), Strength(High), Milliseconds);
        if (Result) Device.Rumbling = Milliseconds > 0 && (Low > 0 || High > 0);
        return Result;
    }
}
