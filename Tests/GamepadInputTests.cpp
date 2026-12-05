// 실제 기기를 조작하지 않는 Core 회귀 검사와 SDL 가상 패드 통합 검사입니다.
#include "Core/Input.h"
#include "FSdlGamepadInput.h"
#include "Platform/Window.h"
#include <SDL3/SDL.h>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
    int Checks{};
    void Check(bool Value, const char* Message) {
        ++Checks;
        if (!Value) throw std::runtime_error(Message);
    }
    void CoreTests() {
        using namespace Core;
        FInput Input;
        Input.SetFocused(true);
        Input.SetGameInputEnabled(true);
        Input.BeginFrame();
        FGamepadState Pad;
        Pad.Connected = true;
        Pad.DeviceId = 7;
        Input.SetGamepadState(0, Pad);
        Check(Input.WasGamepadConnected(0) && Input.GetGamepadCount() == 1, "connect transition");
        Input.BeginFrame();
        Check(!Input.WasGamepadConnected(0), "connect is one-frame");
        Pad.Buttons = GamepadButtonMask(EGamepadButton::South);
        Pad.LeftStick = {.8f, .2f};
        Pad.LeftTrigger = .5f;
        Input.SetGamepadState(0, Pad);
        Check(Input.WasGamepadButtonPressed(0, EGamepadButton::South, EInputRoute::Game), "game button press");
        Check(Input.IsGamepadButtonDown(0, EGamepadButton::South), "held state");
        Check(Input.GetGamepadState(0, EInputRoute::Game).LeftStick.x == .8f, "analog input");
        Input.SetKey(EKey::W, true);
        Check(Input.IsDown(EKey::W), "keyboard unaffected");
        Input.BeginFrame();
        Input.SetGamepadState(0, Pad);
        Check(!Input.WasGamepadButtonPressed(0, EGamepadButton::South), "held does not repeat");
        Input.SetGameInputEnabled(false);
        Check(Input.GetGamepadState(0, EInputRoute::Game).Buttons == 0, "disabled game route");
        Check(Input.GetGamepadState(0, EInputRoute::Game).LeftTrigger == 0, "disabled game analog");
        Check(Input.IsGamepadButtonDown(0, EGamepadButton::South), "application route independent");
        Input.SetGameInputEnabled(true);
        Input.BeginFrame();
        Input.SetGamepadState(0, Pad);
        Check(!Input.IsGamepadButtonDown(0, EGamepadButton::South, EInputRoute::Game), "held at enable blocked");
        Check(Input.GetGamepadState(0, EInputRoute::Game).LeftStick.x == 0, "enable waits for neutral");
        Pad.Buttons = 0;
        Pad.LeftStick = {};
        Pad.LeftTrigger = 0;
        Input.SetGamepadState(0, Pad);
        Check(!Input.WasGamepadButtonReleased(0, EGamepadButton::South, EInputRoute::Game), "blocked release not delivered");
        Input.BeginFrame();
        Pad.Buttons = GamepadButtonMask(EGamepadButton::South);
        Input.SetGamepadState(0, Pad);
        Check(Input.WasGamepadButtonPressed(0, EGamepadButton::South, EInputRoute::Game), "fresh press after enable");
        Input.SetFocused(false);
        Check(Input.GetGamepadState().Buttons == 0 && Input.GetGamepadCount() == 1, "focus loss masks input, keeps device");
        Input.BeginFrame();
        Input.SetGamepadState(0, Pad);
        Input.SetFocused(true);
        Input.BeginFrame();
        Input.SetGamepadState(0, Pad);
        Check(!Input.IsGamepadButtonDown(0, EGamepadButton::South), "focus regain does not fire held button");
        Pad.Buttons = 0;
        Input.SetGamepadState(0, Pad);
        Input.BeginFrame();
        Pad.Buttons = GamepadButtonMask(EGamepadButton::South);
        Input.SetGamepadState(0, Pad);
        Check(Input.WasGamepadButtonPressed(0, EGamepadButton::South), "fresh press after focus regain");
        Input.BeginFrame();
        Input.SetGamepadState(0, {});
        Check(Input.WasGamepadDisconnected(0) && Input.GetGamepadCount() == 0, "disconnect transition");
        Check(Input.WasGamepadButtonReleased(0, EGamepadButton::South), "disconnect releases button");
        Check(Input.GetGamepadState().LeftTrigger == 0, "disconnect clears analog");
        Input.BeginFrame();
        Check(!Input.WasGamepadDisconnected(0), "disconnect is one-frame");
        Input.SetGamepadState(0, Pad);
        Check(!Input.IsGamepadButtonDown(0, EGamepadButton::South), "held at hotplug blocked");
        Input.SetGamepadState(999, Pad);
        Check(!Input.IsGamepadConnected(999) && Input.GetGamepadState(999).Buttons == 0, "invalid slot safe");
        Check(!Input.IsGamepadButtonDown(0, static_cast<EGamepadButton>(255)), "invalid button safe");
        Pad.Buttons = 0;
        Pad.LeftStick = {};
        Input.SetGamepadState(0, Pad);
        Pad.LeftStick = {std::numeric_limits<float>::quiet_NaN(), 9};
        Pad.RightTrigger = std::numeric_limits<float>::infinity();
        Input.SetGamepadState(0, Pad);
        Check(Input.GetGamepadState().LeftStick.x == 0 && Input.GetGamepadState().LeftStick.y == 1, "axis sanitization");
        Check(Input.GetGamepadState().RightTrigger == 0, "trigger sanitization");
        Pad.DeviceId = 8;
        Input.SetGamepadState(0, Pad);
        Check(Input.WasGamepadConnected(0) && Input.WasGamepadDisconnected(0), "device replacement");
        Input.SetFocused(false);
        Input.BeginFrame();
        Pad.Buttons = GamepadButtonMask(EGamepadButton::East);
        Input.SetGamepadState(0, Pad);
        Input.SetFocused(true);
        Check(!Input.WasGamepadButtonReleased(0, EGamepadButton::East), "focus return has no phantom release");
        Check(!Input.WasGamepadButtonPressed(0, EGamepadButton::East), "background press not replayed");
        Input.BeginFrame();
        Pad.Buttons = 0;
        Input.SetGamepadState(0, Pad);
        Pad.Buttons = GamepadButtonMask(EGamepadButton::South);
        Input.SetGamepadState(0, Pad);
        Input.SetGamepadState(0, {});
        Check(!Input.WasGamepadButtonPressed(0, EGamepadButton::South), "disconnect cancels pending press");
        Check(Input.WasGamepadButtonReleased(0, EGamepadButton::South), "same-frame disconnect releases");
        for (Index_t Slot = 0; Slot < FInput::MaxGamepads; ++Slot) {
            Pad.DeviceId = static_cast<Uint32>(100 + Slot);
            Pad.Buttons = 0;
            Input.SetGamepadState(Slot, Pad);
        }
        Check(Input.GetGamepadCount() == 4, "four independent slots");
        Input.SetGamepadState(1, {});
        Check(Input.GetGamepadCount() == 3 && Input.GetGamepadState(2).DeviceId == 102, "disconnect preserves other slots");
        const FInput Copy = Input;
        Input.SetGamepadState(2, {});
        Check(Copy.IsGamepadConnected(2) && !Input.IsGamepadConnected(2), "frame snapshots own their state");
    }

    struct FRumble { Uint16 Low{}, High{}; };
    bool SDLCALL Rumble(void* Data, Uint16 Low, Uint16 High) {
        *static_cast<FRumble*>(Data) = {Low, High};
        return true;
    }
    Index_t FindSlot(const Core::FInput& Input, SDL_JoystickID Id) {
        for (Index_t Slot = 0; Slot < Core::FInput::MaxGamepads; ++Slot)
            if (Input.GetGamepadState(Slot).DeviceId == Id) return Slot;
        throw std::runtime_error("virtual device not discovered");
    }
    void SdlTests() {
        Platform::FSdlGamepadInput Backend;
        Check(Backend.Initialize(), SDL_GetError());
        Check(SDL_WasInit(SDL_INIT_VIDEO) == 0, "SDL video not initialized");
        Core::FInput Input;
        Input.SetFocused(true);
        Input.SetGameInputEnabled(true);
        FRumble Feedback;
        SDL_VirtualJoystickDesc Desc;
        SDL_INIT_INTERFACE(&Desc);
        Desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        Desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        Desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        Desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        Desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        Desc.name = "Macaw Virtual Gamepad Test";
        Desc.userdata = &Feedback;
        Desc.Rumble = Rumble;
        const auto Id = SDL_AttachVirtualJoystick(&Desc);
        Check(Id != 0, SDL_GetError());
        auto* Joystick = SDL_OpenJoystick(Id);
        Check(Joystick != nullptr, SDL_GetError());
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
        Input.BeginFrame();
        Backend.Poll(Input);
        const auto Slot = FindSlot(Input, Id);
        Check(Input.IsGamepadConnected(Slot), "SDL virtual connect");
        Input.BeginFrame();
        SDL_SetJoystickVirtualButton(Joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_LEFTX, 2000);
        Backend.Poll(Input);
        Check(Input.WasGamepadButtonPressed(Slot, Core::EGamepadButton::South, Core::EInputRoute::Game), "SDL button mapping");
        Check(Input.GetGamepadState(Slot).LeftStick.x == 0, "SDL stick deadzone");
        Input.BeginFrame();
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_LEFTY, -32768);
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
        Backend.Poll(Input);
        const auto State = Input.GetGamepadState(Slot);
        Check(State.LeftStick.x > .70f && State.LeftStick.y > .70f, "SDL stick sign and diagonal");
        Check(std::hypot(State.LeftStick.x, State.LeftStick.y) <= 1.0001f, "radial diagonal normalized");
        Check(State.RightTrigger == 1, "SDL trigger range");
        Check(Backend.Rumble(Slot, .4f, .8f, 1000), "virtual rumble supported");
        Check(Feedback.Low > 0 && Feedback.High > Feedback.Low, "rumble strengths");
        Input.SetFocused(false);
        Input.BeginFrame();
        Backend.Poll(Input);
        Check(Feedback.Low == 0 && Feedback.High == 0, "rumble stops on focus loss");
        Input.SetFocused(true);
        Input.BeginFrame();
        Backend.Poll(Input);
        Check(Input.GetGamepadState(Slot).LeftStick.x == 0, "SDL held stick blocked after focus regain");
        SDL_SetJoystickVirtualButton(Joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_LEFTY, 0);
        SDL_SetJoystickVirtualAxis(Joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
        Input.BeginFrame(); Backend.Poll(Input);
        SDL_SetJoystickVirtualButton(Joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
        Input.BeginFrame(); Backend.Poll(Input);
        Check(Input.WasGamepadButtonPressed(Slot, Core::EGamepadButton::South), "SDL fresh button after focus return");
        SDL_CloseJoystick(Joystick);
        Check(SDL_DetachVirtualJoystick(Id), SDL_GetError());
        Input.BeginFrame(); Backend.Poll(Input);
        Check(Input.WasGamepadDisconnected(Slot) && !Input.IsGamepadConnected(Slot), "SDL hot unplug");
        Backend.Shutdown();
        Backend.Shutdown();
        Check(!Backend.Rumble(Slot, 1, 1, 100), "shutdown rejects rumble");
    }
    void WindowTests() {
        Platform::FWindowsApplication First, Second;
        First.SetQuitOnClose(false);
        Second.SetQuitOnClose(false);
        Check(First.Create(L"Gamepad hidden window test A", 64, 64, false), "first Win32 window");
        Check(Second.Create(L"Gamepad hidden window test B", 64, 64, false), "second Win32 window");
        First.GetInput().SetFocused(true);
        First.GetInput().SetGameInputEnabled(true);
        Second.GetInput().SetFocused(true);
        Second.GetInput().SetGameInputEnabled(true);
        SDL_VirtualJoystickDesc Desc;
        SDL_INIT_INTERFACE(&Desc);
        Desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        Desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        Desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        Desc.name = "Macaw Window Lifetime Test";
        const auto Id = SDL_AttachVirtualJoystick(&Desc);
        Check(Id != 0, SDL_GetError());
        auto* Joystick = SDL_OpenJoystick(Id);
        Check(Joystick != nullptr, SDL_GetError());
        Check(First.PumpMessages() && Second.PumpMessages(), "Win32 pumps continue");
        const auto FirstSlot = FindSlot(First.GetInput(), Id);
        const auto SecondSlot = FindSlot(Second.GetInput(), Id);
        SDL_SetJoystickVirtualButton(Joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
        First.PumpMessages(); Second.PumpMessages();
        Check(First.GetInput().WasGamepadButtonPressed(FirstSlot, Core::EGamepadButton::South), "first window input");
        Check(Second.GetInput().WasGamepadButtonPressed(SecondSlot, Core::EGamepadButton::South), "second window input");
        First.Shutdown();
        Check(First.GetInput().GetGamepadCount() == 0, "window shutdown clears input");
        SDL_SetJoystickVirtualButton(Joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
        Check(Second.PumpMessages(), "second window survives first shutdown");
        Check(Second.GetInput().WasGamepadButtonReleased(SecondSlot, Core::EGamepadButton::South), "shared SDL lifetime preserved");
        SDL_CloseJoystick(Joystick);
        SDL_DetachVirtualJoystick(Id);
        Second.PumpMessages();
        Check(Second.GetInput().WasGamepadDisconnected(SecondSlot), "window hot unplug");
        Second.Shutdown();
        Check(SDL_WasInit(SDL_INIT_GAMEPAD) == 0, "last window releases SDL subsystem");
    }
}
int main() {
    try { CoreTests(); SdlTests(); WindowTests(); std::cout << "PASS: " << Checks << " Core + SDL + Win32 gamepad checks\n"; return 0; }
    catch (const std::exception& Error) { std::cerr << "FAIL after " << Checks << ": " << Error.what() << "\n"; return 1; }
}
