/** @file GamepadInput.cpp
 * @brief 프레임 전이, 포커스와 게임 입력 경로를 적용한 게임패드 상태입니다.
 * @ingroup Core
 */
#include "Core/Input.h"
#include <algorithm>
#include <cmath>

namespace Core {
    namespace {
        float FiniteClamp(float Value, float Low, float High) {
            return std::isfinite(Value) ? std::clamp(Value, Low, High) : 0.0f;
        }
        bool Neutral(const FGamepadState& State) {
            return State.LeftStick.x == 0 && State.LeftStick.y == 0 && State.RightStick.x == 0
                && State.RightStick.y == 0 && State.LeftTrigger == 0 && State.RightTrigger == 0;
        }
    }

    void FInput::BeginGamepadFrame() {
        for (auto& Pad : mGamepads) {
            Pad.Pressed = Pad.Released = Pad.GamePressed = Pad.GameReleased = 0;
            Pad.ConnectedThisFrame = Pad.DisconnectedThisFrame = false;
        }
    }

    void FInput::BlockGamepads(bool FocusChange) {
        for (auto& Pad : mGamepads) {
            Pad.GameBlocked |= Pad.State.Buttons;
            Pad.GameAxesBlocked = true;
            Pad.GamePressed = Pad.GameReleased = 0;
            if (FocusChange) {
                if (mFocused) Pad.Released |= Pad.State.Buttons & ~Pad.ApplicationBlocked;
                else Pad.Released = 0;
                Pad.Pressed = 0;
                Pad.ApplicationBlocked |= Pad.State.Buttons;
                Pad.ApplicationAxesBlocked = true;
            }
        }
    }

    void FInput::SetGamepadState(Index_t Index, const FGamepadState& State) {
        if (Index >= MaxGamepads) return;
        auto& Pad = mGamepads[Index];
        FGamepadState Next = State.Connected ? State : FGamepadState{};
        Next.Buttons &= (Uint32{1} << static_cast<Uint8>(EGamepadButton::Count)) - 1;
        Next.LeftStick = {FiniteClamp(Next.LeftStick.x, -1, 1), FiniteClamp(Next.LeftStick.y, -1, 1)};
        Next.RightStick = {FiniteClamp(Next.RightStick.x, -1, 1), FiniteClamp(Next.RightStick.y, -1, 1)};
        Next.LeftTrigger = FiniteClamp(Next.LeftTrigger, 0, 1);
        Next.RightTrigger = FiniteClamp(Next.RightTrigger, 0, 1);
        const bool Replaced = Pad.State.Connected && Next.Connected && Pad.State.DeviceId != Next.DeviceId;
        if (Pad.State.Connected && (!Next.Connected || Replaced)) {
            Pad.Pressed = Pad.GamePressed = 0;
            Pad.DisconnectedThisFrame = true;
            Pad.Released |= Pad.State.Buttons & ~Pad.ApplicationBlocked;
            if (CanRead(EInputRoute::Game)) Pad.GameReleased |= Pad.State.Buttons & ~Pad.GameBlocked;
        }
        if (Next.Connected && (!Pad.State.Connected || Replaced)) {
            Pad.ConnectedThisFrame = true;
            Pad.ApplicationBlocked = Pad.GameBlocked = Next.Buttons;
            Pad.ApplicationAxesBlocked = Pad.GameAxesBlocked = true;
        }
        const Uint32 Previous = Replaced ? 0 : Pad.State.Buttons;
        const Uint32 Pressed = Next.Buttons & ~Previous;
        const Uint32 Released = Previous & ~Next.Buttons;
        if (mFocused) {
            Pad.Pressed |= Pressed & ~Pad.ApplicationBlocked;
            Pad.Released |= Released & ~Pad.ApplicationBlocked;
            if (CanRead(EInputRoute::Game)) {
                Pad.GamePressed |= Pressed & ~Pad.GameBlocked;
                Pad.GameReleased |= Released & ~Pad.GameBlocked;
            }
        }
        Pad.ApplicationBlocked &= Next.Buttons;
        Pad.GameBlocked &= Next.Buttons;
        if (Neutral(Next)) Pad.ApplicationAxesBlocked = Pad.GameAxesBlocked = false;
        Pad.State = std::move(Next);
    }

    FGamepadState FInput::GetGamepadState(Index_t Index, EInputRoute Route) const {
        if (Index >= MaxGamepads) return {};
        const auto& Pad = mGamepads[Index];
        auto Result = Pad.State;
        if (!mFocused || !CanRead(Route)) {
            Result.Buttons = 0;
            Result.LeftStick = Result.RightStick = {};
            Result.LeftTrigger = Result.RightTrigger = 0;
        } else {
            Result.Buttons &= ~(Route == EInputRoute::Game ? Pad.GameBlocked : Pad.ApplicationBlocked);
            if (Route == EInputRoute::Game ? Pad.GameAxesBlocked : Pad.ApplicationAxesBlocked) {
                Result.LeftStick = Result.RightStick = {};
                Result.LeftTrigger = Result.RightTrigger = 0;
            }
        }
        return Result;
    }

    bool FInput::IsGamepadConnected(Index_t Index) const {
        return Index < MaxGamepads && mGamepads[Index].State.Connected;
    }
    Index_t FInput::GetGamepadCount() const {
        return static_cast<Index_t>(std::count_if(mGamepads.begin(), mGamepads.end(), [](const auto& Pad) { return Pad.State.Connected; }));
    }
    bool FInput::WasGamepadConnected(Index_t Index) const {
        return Index < MaxGamepads && mGamepads[Index].ConnectedThisFrame;
    }
    bool FInput::WasGamepadDisconnected(Index_t Index) const {
        return Index < MaxGamepads && mGamepads[Index].DisconnectedThisFrame;
    }
    bool FInput::IsGamepadButtonDown(Index_t Index, EGamepadButton Button, EInputRoute Route) const {
        if (Index >= MaxGamepads || !mFocused || !CanRead(Route)) return false;
        const auto& Pad = mGamepads[Index];
        const Uint32 Blocked = Route == EInputRoute::Game ? Pad.GameBlocked : Pad.ApplicationBlocked;
        return (Pad.State.Buttons & ~Blocked & GamepadButtonMask(Button)) != 0;
    }
    bool FInput::WasGamepadButtonPressed(Index_t Index, EGamepadButton Button, EInputRoute Route) const {
        if (Index >= MaxGamepads || !mFocused || !CanRead(Route)) return false;
        const auto& Pad = mGamepads[Index];
        return ((Route == EInputRoute::Game ? Pad.GamePressed : Pad.Pressed) & GamepadButtonMask(Button)) != 0;
    }
    bool FInput::WasGamepadButtonReleased(Index_t Index, EGamepadButton Button, EInputRoute Route) const {
        if (Index >= MaxGamepads || !mFocused || !CanRead(Route)) return false;
        const auto& Pad = mGamepads[Index];
        return ((Route == EInputRoute::Game ? Pad.GameReleased : Pad.Released) & GamepadButtonMask(Button)) != 0;
    }
}
