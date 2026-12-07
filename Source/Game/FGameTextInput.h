#pragma once

#include "Core/Math/FVector2.h"
#include "Engine/UI/FWidgetDrawList.h"

#include <Windows.h>
#include <string>
#include <string_view>

namespace Renderer {
    class FRenderer;
}

namespace Game {

    class FGameTextInput {
    public:
        explicit FGameTextInput(std::size_t Capacity, std::wstring Text = {});

    public:
        static Core::FString ToUtf8(std::wstring_view Value);
        static std::size_t PreviousCharacter(std::wstring_view Text, std::size_t Position);

        Core::FString GetText() const;
        void Clear();
        void SelectAll();
        bool TakeSubmit();
        bool TakeCancel();

        bool HandleMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam);
        void CompleteComposition(HWND Window);
        void CancelComposition(HWND Window);
        void Draw(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Field, float Scale, const Core::FString& Placeholder, HWND Window, const Renderer::FRenderer& TextRenderer, bool Focused, bool Clicked, float MouseX);

    private:
        void HandleCharacter(wchar_t Character);
        bool HandleKey(HWND Window, WPARAM Key, bool Repeated);
        void HandleComposition(HWND Window, wchar_t Character, LPARAM Flags);
        void FinishComposition(HWND Window, DWORD Action);
        void ClearComposition();
        void PositionCandidate(HWND Window, DWORD Candidates) const;

        void SetCaret(std::size_t Position, bool ExtendSelection = false);
        std::size_t GetSelectionCapacity() const;
        void ReplaceSelection(std::wstring_view Text);

    private:
        std::size_t mCapacity{};
        std::wstring mText{};
        std::wstring mComposition{};
        std::size_t mCaret{};
        std::size_t mAnchor{};
        std::size_t mCompositionCaret{};
        POINT mCandidatePosition{};
        ULONGLONG mCaretMovedAt{};
        wchar_t mHighSurrogate{};
        bool mComposing{};
        bool mSubmitPressed{};
        bool mCancelPressed{};
    };

}
