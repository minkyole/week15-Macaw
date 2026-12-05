#include "FGamepadLuaBindings.h"

namespace Engine {
    void RegisterGamepadButtons(sol::state_view Lua) {
        using B = Core::EGamepadButton;
        Lua.new_enum<B>("GamepadButton", {
            {"South", B::South}, {"East", B::East}, {"West", B::West}, {"North", B::North},
            {"Back", B::Back}, {"Guide", B::Guide}, {"Start", B::Start},
            {"LeftStick", B::LeftStick}, {"RightStick", B::RightStick},
            {"LeftShoulder", B::LeftShoulder}, {"RightShoulder", B::RightShoulder},
            {"DpadUp", B::DpadUp}, {"DpadDown", B::DpadDown}, {"DpadLeft", B::DpadLeft}, {"DpadRight", B::DpadRight},
            {"Touchpad", B::Touchpad}, {"Misc1", B::Misc1},
            {"LeftPaddle1", B::LeftPaddle1}, {"RightPaddle1", B::RightPaddle1},
            {"LeftPaddle2", B::LeftPaddle2}, {"RightPaddle2", B::RightPaddle2},
            {"Misc2", B::Misc2}, {"Misc3", B::Misc3}, {"Misc4", B::Misc4}, {"Misc5", B::Misc5}, {"Misc6", B::Misc6}
        });
    }
    void BindGamepadInput(sol::table& Table, const Core::FInput& FrameInput, std::function<bool()> CanRead) {
        // 잘못된 음수 슬롯은 MaxGamepads로 보내 빈 상태/false를 반환합니다.
        const auto Slot = [](sol::optional<Int32> Value) -> Index_t {
            const auto Index = Value.value_or(0);
            return Index >= 0 && Index < static_cast<Int32>(Core::FInput::MaxGamepads) ? static_cast<Index_t>(Index) : Core::FInput::MaxGamepads;
        };
        Table["GetGamepadCount"] = [&FrameInput, CanRead] { return CanRead() ? FrameInput.GetGamepadCount() : 0; };
        Table["IsGamepadConnected"] = [&FrameInput, CanRead, Slot](sol::optional<Int32> Index) {
            return CanRead() && FrameInput.IsGamepadConnected(Slot(Index));
        };
        Table["WasGamepadConnected"] = [&FrameInput, CanRead, Slot](sol::optional<Int32> Index) {
            return CanRead() && FrameInput.WasGamepadConnected(Slot(Index));
        };
        Table["WasGamepadDisconnected"] = [&FrameInput, CanRead, Slot](sol::optional<Int32> Index) {
            return CanRead() && FrameInput.WasGamepadDisconnected(Slot(Index));
        };
        Table["IsGamepadButtonDown"] = [&FrameInput, CanRead, Slot](Core::EGamepadButton Button, sol::optional<Int32> Index) {
            return CanRead() && FrameInput.IsGamepadButtonDown(Slot(Index), Button, Core::EInputRoute::Game);
        };
        Table["WasGamepadButtonPressed"] = [&FrameInput, CanRead, Slot](Core::EGamepadButton Button, sol::optional<Int32> Index) {
            return CanRead() && FrameInput.WasGamepadButtonPressed(Slot(Index), Button, Core::EInputRoute::Game);
        };
        Table["WasGamepadButtonReleased"] = [&FrameInput, CanRead, Slot](Core::EGamepadButton Button, sol::optional<Int32> Index) {
            return CanRead() && FrameInput.WasGamepadButtonReleased(Slot(Index), Button, Core::EInputRoute::Game);
        };
        Table["GetGamepadState"] = [&FrameInput, CanRead, Slot](sol::this_state State, sol::optional<Int32> Index) {
            sol::state_view Lua{State};
            const auto Pad = CanRead() ? FrameInput.GetGamepadState(Slot(Index), Core::EInputRoute::Game) : Core::FGamepadState{};
            auto Result = Lua.create_table();
            Result["Connected"] = Pad.Connected;
            Result["DeviceId"] = Pad.DeviceId;
            Result["Name"] = Pad.Name;
            const char* Type = Pad.Type == Core::EGamepadType::PlayStation ? "PlayStation" : Pad.Type == Core::EGamepadType::Xbox ? "Xbox"
                : Pad.Type == Core::EGamepadType::Nintendo ? "Nintendo" : "Unknown";
            Result["Type"] = Type;
            Result["Vendor"] = Pad.Vendor;
            Result["Product"] = Pad.Product;
            Result["LeftX"] = Pad.LeftStick.x;
            Result["LeftY"] = Pad.LeftStick.y;
            Result["RightX"] = Pad.RightStick.x;
            Result["RightY"] = Pad.RightStick.y;
            Result["LeftTrigger"] = Pad.LeftTrigger;
            Result["RightTrigger"] = Pad.RightTrigger;
            return Result;
        };
    }
}
