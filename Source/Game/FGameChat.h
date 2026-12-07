#pragma once

#include "FClientSession.h"
#include "FGameTextInput.h"

namespace Game {

    class FGameChat {
    public:
        bool IsOpen() const;
        void Open();
        void Close(HWND Window);
        void Reset(HWND Window);
        bool HandleMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam);
        void UpdateInput(HWND Window, const Core::FInput& Input, Game::FNetConnection& Connection, std::size_t HistorySize);
        void Draw(Engine::FWidgetDrawList& DrawList, const FVector2& Size, HWND Window, const Core::FInput& Input, const Renderer::FRenderer& TextRenderer, const std::deque<Game::FClientSession::FReceivedChat>& History);

    private:
        Game::FGameTextInput mInput{Game::MaxChatCharacters};
        std::chrono::steady_clock::time_point mNextSendTime{};
        Core::FString mNotice{};
        std::size_t mHistoryOffset{};
        bool mOpen{};
    };

}
