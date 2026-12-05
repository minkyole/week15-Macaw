#include "Input/FGamepadLuaBindings.h"
#include <iostream>
#include <stdexcept>

int main() {
    try {
        sol::state Lua;
        Lua.open_libraries(sol::lib::base);
        Engine::RegisterGamepadButtons(Lua);
        Core::FInput Frame;
        Frame.SetFocused(true);
        Frame.SetGameInputEnabled(true);
        Frame.BeginFrame();
        Core::FGamepadState Pad;
        Pad.Connected = true; Pad.DeviceId = 25; Pad.Name = "DualSense Test";
        Pad.Type = Core::EGamepadType::PlayStation;
        Frame.SetGamepadState(0, Pad);
        bool Owner = true;
        auto Table = Lua.create_named_table("Input");
        Engine::BindGamepadInput(Table, Frame, [&] { return Owner; });
        Lua.script(R"(
            assert(GamepadButton.South == 0)
            assert(Input.GetGamepadCount() == 1 and Input.IsGamepadConnected())
            assert(Input.WasGamepadConnected(0))
            local s = Input.GetGamepadState()
            assert(s.Connected and s.Type == 'PlayStation' and s.Name == 'DualSense Test' and s.DeviceId == 25)
            s.LeftX = 999
            assert(Input.GetGamepadState().LeftX == 0)
            assert(not Input.IsGamepadConnected(-1) and not Input.IsGamepadConnected(99))
            assert(not Input.GetGamepadState(-1).Connected)
        )");
        Frame.BeginFrame();
        Pad.Buttons = Core::GamepadButtonMask(Core::EGamepadButton::South);
        Pad.LeftStick = {.4f, .8f}; Pad.LeftTrigger = .75f;
        Frame.SetGamepadState(0, Pad);
        Lua.script(R"(
            assert(Input.IsGamepadButtonDown(GamepadButton.South))
            assert(Input.WasGamepadButtonPressed(GamepadButton.South, 0))
            assert(not Input.IsGamepadButtonDown(GamepadButton.South, -1))
            local s = Input.GetGamepadState()
            assert(s.LeftX > .39 and s.LeftY > .79 and s.LeftTrigger == .75)
        )");
        Owner = false;
        Lua.script(R"(
            assert(Input.GetGamepadCount() == 0 and not Input.IsGamepadConnected())
            assert(not Input.IsGamepadButtonDown(GamepadButton.South))
            assert(not Input.WasGamepadButtonPressed(GamepadButton.South))
            assert(not Input.GetGamepadState().Connected and Input.GetGamepadState().LeftX == 0)
        )");
        Owner = true;
        Frame.SetGameInputEnabled(false);
        Lua.script(R"(
            assert(Input.IsGamepadConnected() and Input.GetGamepadState().Type == 'PlayStation')
            assert(not Input.IsGamepadButtonDown(GamepadButton.South))
            assert(Input.GetGamepadState().LeftX == 0 and Input.GetGamepadState().LeftTrigger == 0)
        )");
        Frame.SetGameInputEnabled(true);
        Frame.BeginFrame();
        Pad.Buttons = 0; Pad.LeftStick = {}; Pad.LeftTrigger = 0;
        Frame.SetGamepadState(0, Pad);
        Frame.BeginFrame();
        Pad.Buttons = Core::GamepadButtonMask(Core::EGamepadButton::East);
        Frame.SetGamepadState(0, Pad);
        Frame.BeginFrame();
        Pad.Buttons = 0;
        Frame.SetGamepadState(0, Pad);
        Lua.script("assert(Input.WasGamepadButtonReleased(GamepadButton.East))");
        Frame.SetGamepadState(0, {});
        Lua.script("assert(Input.WasGamepadDisconnected() and not Input.GetGamepadState().Connected)");
        Frame = {};
        Lua.script("assert(Input.GetGamepadCount() == 0 and not Input.WasGamepadDisconnected())");
        std::cout << "PASS: Lua gamepad enums, defaults, metadata, axes, transitions, ownership, routes, invalid slots and snapshot replacement\n";
        return 0;
    } catch (const std::exception& Error) { std::cerr << Error.what() << '\n'; return 1; }
}
