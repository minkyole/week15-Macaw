#include "FGameChat.h"

#include "Core/Input.h"
#include "Network/NetTransport.h"
#include "Renderer/Renderer.h"

#include <algorithm>

namespace Game {

    namespace {
        const FVector4 Panel{0.06f, 0.055f, 0.065f, 0.9f};
        const FVector4 Cream{0.99f, 0.94f, 0.83f, 1.0f};
        const FVector4 Gold{0.95f, 0.73f, 0.40f, 1.0f};
        const FVector4 Muted{0.77f, 0.74f, 0.71f, 1.0f};
        constexpr std::chrono::seconds MessageDisplayTime{8};
        constexpr std::chrono::milliseconds SendInterval{500};

        void AddLabel(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect, const Core::FString& Text, float FontSize, const FVector4& Color, Engine::EWidgetHorizontalAlignment Alignment = Engine::EWidgetHorizontalAlignment::Left) {
            DrawList.AddText(Rect, Text, FontSize, Color, Alignment, Engine::EWidgetVerticalAlignment::Center, 2);
        }

        Core::TArray<Core::FString> WrapMessage(const Core::FString& Text, float Width, const Renderer::FRenderer& Renderer) {
            Core::TArray<Core::FString> Lines{};
            Core::TArray<std::size_t> Boundaries{};
            for (std::size_t Index{}; Index < Text.size(); ++Index) {
                if ((static_cast<unsigned char>(Text[Index]) & 0xc0) != 0x80) {
                    Boundaries.push_back(Index);
                }
            }
            Boundaries.push_back(Text.size());

            float VisibleLeft{};
            const auto Offsets{Renderer.GetViewportLineCaretOffsets(Text, VisibleLeft)};
            for (std::size_t Start{}; Start + 1 < Boundaries.size();) {
                const auto Fit{std::upper_bound(Offsets.begin() + Start + 1, Offsets.end(), Offsets[Start] + Width)};
                std::size_t End{std::max(Start + 1, static_cast<std::size_t>(Fit - Offsets.begin() - 1))};
                if (End + 1 < Boundaries.size()) {
                    const std::size_t Space{Text.rfind(' ', Boundaries[End])};
                    if (Space != Core::FString::npos && Space > Boundaries[Start]) {
                        End = static_cast<std::size_t>(std::lower_bound(Boundaries.begin() + Start + 1, Boundaries.begin() + End + 1, Space) - Boundaries.begin());
                    }
                }
                Lines.emplace_back(Text.substr(Boundaries[Start], Boundaries[End] - Boundaries[Start]));
                Start = End;
                while (Start + 1 < Boundaries.size() && Text[Boundaries[Start]] == ' ') {
                    ++Start;
                }
            }
            return Lines;
        }
    }

    bool FGameChat::IsOpen() const {
        return mOpen;
    }

    void FGameChat::Open() {
        mInput.Clear();
        mNotice.clear();
        mHistoryOffset = 0;
        mOpen = true;
    }

    void FGameChat::Close(HWND Window) {
        if (mOpen) {
            mInput.CancelComposition(Window);
            mOpen = false;
        }
    }

    void FGameChat::Reset(HWND Window) {
        Close(Window);
        mNextSendTime = {};
    }

    bool FGameChat::HandleMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam) {
        return mOpen && mInput.HandleMessage(Window, Message, WParam, LParam);
    }

    void FGameChat::UpdateInput(HWND Window, const Core::FInput& Input, Game::FNetConnection& Connection, std::size_t HistorySize) {
        if (mInput.TakeCancel()) {
            Close(Window);
            return;
        }

        if (Input.WasPressed(Core::EKey::PageUp) && mHistoryOffset + 1 < HistorySize) {
            ++mHistoryOffset;
        }
        if (Input.WasPressed(Core::EKey::PageDown) && mHistoryOffset > 0) {
            --mHistoryOffset;
        }

        if (!mInput.TakeSubmit()) {
            return;
        }

        const Core::FString Draft{mInput.GetText()};
        const auto Start{Draft.find_first_not_of(' ')};
        if (Start == Core::FString::npos) {
            Close(Window);
            return;
        }
        const std::string_view Text{std::string_view{Draft}.substr(Start, Draft.find_last_not_of(' ') - Start + 1)};
        if (!Game::IsValidChatText(Text)) {
            mNotice = "보낼 수 없는 메시지입니다";
            return;
        }

        const auto Now{std::chrono::steady_clock::now()};
        if (Now < mNextSendTime) {
            mNotice = "잠시 후 다시 보내세요";
            return;
        }
        if (!Connection.Queue(Game::ENetMessage::SendChat, Text)) {
            mNotice = "메시지를 보내지 못했습니다";
            return;
        }

        mNextSendTime = Now + SendInterval;
        Close(Window);
    }

    void FGameChat::Draw(Engine::FWidgetDrawList& DrawList, const FVector2& Size, HWND Window, const Core::FInput& Input, const Renderer::FRenderer& TextRenderer, const std::deque<Game::FClientSession::FReceivedChat>& History) {
        const float Scale{std::clamp(Size.y / 800.0f, 0.55f, 1.4f)};
        const float Margin{24.0f * Scale};
        const float Width{std::min(490.0f * Scale, Size.x - 2.0f * Margin)};
        const float Left{Size.x - Margin - Width};
        const float Padding{13.0f * Scale};
        const float FontSize{18.0f * Scale};
        const float RowHeight{25.0f * Scale};
        const float FooterHeight{(mOpen ? 41.0f : 30.0f) * Scale};
        const float FooterTop{Size.y - Margin - FooterHeight};
        const float HeaderHeight{mOpen ? 30.0f * Scale : 0.0f};
        const int RowsThatFit{static_cast<int>((FooterTop - Margin - HeaderHeight - Padding) / RowHeight)};
        if (RowsThatFit < 1 || Width < 120.0f * Scale) {
            return;
        }

        const auto Now{std::chrono::steady_clock::now()};
        const std::size_t RowLimit{static_cast<std::size_t>(std::min(RowsThatFit, mOpen ? 8 : 4))};
        const std::size_t Offset{mOpen && !History.empty() ? std::min(mHistoryOffset, History.size() - 1) : 0};
        Core::TArray<Core::FString> Rows{};
        for (auto Message{History.rbegin() + Offset}; Message != History.rend() && Rows.size() < RowLimit; ++Message) {
            if (!mOpen && Now - Message->mReceivedAt > MessageDisplayTime) {
                break;
            }
            const auto& Chat{Message->mMessage};
            auto Lines{WrapMessage(Chat.mNickname + ": " + Chat.mText, (Width - 2.0f * Padding) / FontSize - 0.3f, TextRenderer)};
            for (auto Line{Lines.rbegin()}; Line != Lines.rend() && Rows.size() < RowLimit; ++Line) {
                Rows.push_back(std::move(*Line));
            }
        }

        if (!mOpen && Rows.empty()) {
            const Engine::FWidgetRect Hint{Size.x - Margin - 82.0f * Scale, FooterTop, 82.0f * Scale, FooterHeight};
            DrawList.AddSolidRect(Hint, Panel, 0);
            AddLabel(DrawList, Hint, "Y  채팅", FontSize, Gold, Engine::EWidgetHorizontalAlignment::Center);
            return;
        }

        const float RowsBottom{FooterTop - 3.0f * Scale};
        const float Top{RowsBottom - static_cast<float>(Rows.size()) * RowHeight - HeaderHeight - 0.5f * Padding};
        DrawList.AddSolidRect({Left, Top, Width, Size.y - Margin - Top}, Panel, 0);
        for (std::size_t Index{}; Index < Rows.size(); ++Index) {
            const float RowTop{RowsBottom - static_cast<float>(Index + 1) * RowHeight};
            AddLabel(DrawList, {Left + Padding, RowTop, Width - 2.0f * Padding, RowHeight}, Rows[Index], FontSize, Cream);
        }

        const Engine::FWidgetRect Footer{Left, FooterTop, Width, FooterHeight};
        if (mOpen) {
            const Engine::FWidgetRect Header{Left + Padding, Top, Width - 2.0f * Padding, HeaderHeight};
            AddLabel(DrawList, Header, mNotice.empty() ? "방 채팅" : mNotice, 16.0f * Scale, Gold);
            if (Width >= 375.0f * Scale) {
                AddLabel(DrawList, Header, "PgUp/PgDn  기록   Esc  닫기", 15.0f * Scale, Muted, Engine::EWidgetHorizontalAlignment::Right);
            }
            const FVector2 Mouse{Input.GetMousePosition()};
            const bool Clicked{Input.WasPressed(Core::EKey::MouseLeft) && Footer.Contains(Mouse.x, Mouse.y)};
            mInput.Draw(DrawList, Footer, Scale, "메시지 입력 · Enter 전송", Window, TextRenderer, true, Clicked, Mouse.x);
        } else {
            AddLabel(DrawList, {Left + Padding, FooterTop, Width - 2.0f * Padding, FooterHeight}, "Y  채팅", FontSize, Gold);
        }
    }

}
