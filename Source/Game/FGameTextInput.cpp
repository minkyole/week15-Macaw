#include "FGameTextInput.h"

#include "Renderer/Renderer.h"

#include <imm.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Game {

    namespace {
        const FVector4 Ink{0.05f, 0.055f, 0.075f, 1.0f};
        const FVector4 Line{0.33f, 0.29f, 0.26f, 1.0f};
        const FVector4 Cream{0.99f, 0.94f, 0.83f, 1.0f};
        const FVector4 Gold{0.95f, 0.73f, 0.40f, 1.0f};
        const FVector4 BrightGold{1.0f, 0.82f, 0.52f, 1.0f};
        const FVector4 Muted{0.76f, 0.73f, 0.71f, 1.0f};
        const FVector4 Selection{0.24f, 0.21f, 0.21f, 1.0f};

        std::size_t NextCharacter(std::wstring_view Text, std::size_t Position) {
            if (Position < Text.size()) {
                Position += Position + 1 < Text.size() && IS_SURROGATE_PAIR(Text[Position], Text[Position + 1]) ? 2 : 1;
            }
            return Position;
        }

        std::size_t CountCharacters(std::wstring_view Text) {
            return std::ranges::count_if(Text, [](wchar_t Character) {
                return !IS_LOW_SURROGATE(Character);
            });
        }

        std::size_t GetInputLength(std::wstring_view Text, std::size_t Capacity) {
            std::size_t End{};
            for (std::size_t Count{}; Count < Capacity && End < Text.size(); ++Count) {
                const wchar_t Character{Text[End]};
                const std::size_t Next{NextCharacter(Text, End)};
                if (Character < L' ' || Character == 0x7f || ((IS_HIGH_SURROGATE(Character) || IS_LOW_SURROGATE(Character)) && Next == End + 1)) {
                    break;
                }
                End = Next;
            }
            return End;
        }

        std::wstring ReadImeString(HIMC Context, DWORD Type) {
            const LONG Bytes{ImmGetCompositionStringW(Context, Type, nullptr, 0)};
            if (Bytes <= 0) {
                return {};
            }

            std::wstring Text{};
            Text.resize(Bytes / sizeof(wchar_t));
            const LONG Read{ImmGetCompositionStringW(Context, Type, Text.data(), Bytes)};
            Text.resize(Read > 0 ? Read / sizeof(wchar_t) : 0);
            return Text;
        }

    }

    FGameTextInput::FGameTextInput(std::size_t Capacity, std::wstring Text)
		:	mCapacity(Capacity),
			mText(std::move(Text)),
			mCaret(mText.size()),
			mAnchor(mCaret) {
    }

    Core::FString FGameTextInput::ToUtf8(std::wstring_view Value) {
        Core::FString Text{};
        const int Length{static_cast<int>(Value.size())};
        const int Bytes{WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, Value.data(), Length, nullptr, 0, nullptr, nullptr)};
        if (Bytes > 0) {
            Text.resize(static_cast<std::size_t>(Bytes));
            WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, Value.data(), Length, Text.data(), Bytes, nullptr, nullptr);
        }
        return Text;
    }

    std::size_t FGameTextInput::PreviousCharacter(std::wstring_view Text, std::size_t Position) {
        if (Position > 0) {
            --Position;
            if (Position > 0 && IS_SURROGATE_PAIR(Text[Position - 1], Text[Position])) {
                --Position;
            }
        }
        return Position;
    }

    Core::FString FGameTextInput::GetText() const {
        return ToUtf8(mText);
    }

    void FGameTextInput::Clear() {
        mText.clear();
        SetCaret(0);
    }

    void FGameTextInput::SelectAll() {
        SetCaret(mText.size());
        mAnchor = 0;
    }

    bool FGameTextInput::TakeSubmit() {
        return std::exchange(mSubmitPressed, false);
    }

    bool FGameTextInput::TakeCancel() {
        return std::exchange(mCancelPressed, false);
    }

    bool FGameTextInput::HandleMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam) {
        switch (Message) {
        case WM_IME_SETCONTEXT:
            DefWindowProcW(Window, Message, WParam, LParam & ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW));
            return true;
        case WM_KILLFOCUS:
            CancelComposition(Window);
            return false;
        case WM_KEYDOWN:
            return HandleKey(Window, WParam, (LParam & (1LL << 30)) != 0);
        case WM_CHAR:
            if (!mComposing) {
                HandleCharacter(static_cast<wchar_t>(WParam));
            }
            return true;
        case WM_IME_CHAR:
            ClearComposition();
            HandleCharacter(static_cast<wchar_t>(WParam));
            return true;
        case WM_IME_STARTCOMPOSITION:
            mComposing = true;
            mHighSurrogate = {};
            PositionCandidate(Window, 1);
            return true;
        case WM_IME_COMPOSITION:
            HandleComposition(Window, static_cast<wchar_t>(WParam), LParam);
            return true;
        case WM_IME_ENDCOMPOSITION:
            ClearComposition();
            return true;
        case WM_IME_NOTIFY:
            if (WParam == IMN_OPENCANDIDATE) {
                PositionCandidate(Window, static_cast<DWORD>(LParam));
            }
            return false;
        default:
            return false;
        }
    }

    void FGameTextInput::CompleteComposition(HWND Window) {
        FinishComposition(Window, CPS_COMPLETE);
    }

    void FGameTextInput::CancelComposition(HWND Window) {
        FinishComposition(Window, CPS_CANCEL);
        mHighSurrogate = {};
        mSubmitPressed = false;
        mCancelPressed = false;
        mCaretMovedAt = GetTickCount64();
    }

    void FGameTextInput::HandleCharacter(wchar_t Character) {
        const wchar_t HighSurrogate{std::exchange(mHighSurrogate, {})};
        if (IS_HIGH_SURROGATE(Character)) {
            mHighSurrogate = Character;
        } else if (IS_LOW_SURROGATE(Character)) {
            if (HighSurrogate != 0) {
                const wchar_t Pair[]{HighSurrogate, Character};
                ReplaceSelection(std::wstring_view{Pair, 2});
            }
        } else if (Character == L'\b') {
            if (mCaret == mAnchor) {
                mAnchor = PreviousCharacter(mText, mCaret);
            }
            ReplaceSelection({});
        } else if (Character == 1) {
            SelectAll();
        } else if (Character == 22) {
            if (OpenClipboard(nullptr)) {
                const auto Data{GetClipboardData(CF_UNICODETEXT)};
                const auto* Text{Data != nullptr ? static_cast<const wchar_t*>(GlobalLock(Data)) : nullptr};
                if (Text != nullptr) {
                    const std::size_t Length{std::min<std::size_t>(GlobalSize(Data) / sizeof(wchar_t), mCapacity * 2)};
                    const std::wstring_view Paste{Text, Length};
                    if (GetInputLength(Paste, GetSelectionCapacity()) > 0) {
                        ReplaceSelection(Paste);
                    }
                    GlobalUnlock(Data);
                }
                CloseClipboard();
            }
        } else if (Character >= L' ' && Character != 0x7f) {
            ReplaceSelection(std::wstring_view{&Character, 1});
        }
    }

    bool FGameTextInput::HandleKey(HWND Window, WPARAM Key, bool Repeated) {
        if (Key == VK_RETURN || Key == VK_ESCAPE) {
            if (!Repeated) {
                if (mComposing) {
                    FinishComposition(Window, Key == VK_RETURN ? CPS_COMPLETE : CPS_CANCEL);
                } else if (Key == VK_RETURN) {
                    mSubmitPressed = true;
                } else {
                    mCancelPressed = true;
                }
            }
            return true;
        }

        if (Key != VK_LEFT && Key != VK_RIGHT && Key != VK_HOME && Key != VK_END && Key != VK_DELETE) {
            return false;
        }
        FinishComposition(Window, CPS_COMPLETE);

        const bool ExtendSelection{GetKeyState(VK_SHIFT) < 0};
        const auto [Start, End]{std::minmax(mCaret, mAnchor)};
        switch (Key) {
        case VK_LEFT:
            SetCaret(!ExtendSelection && Start != End ? Start : PreviousCharacter(mText, mCaret), ExtendSelection);
            break;
        case VK_RIGHT:
            SetCaret(!ExtendSelection && Start != End ? End : NextCharacter(mText, mCaret), ExtendSelection);
            break;
        case VK_HOME:
            SetCaret(0, ExtendSelection);
            break;
        case VK_END:
            SetCaret(mText.size(), ExtendSelection);
            break;
        case VK_DELETE:
            if (Start == End) {
                mAnchor = NextCharacter(mText, mCaret);
            }
            ReplaceSelection({});
            break;
        }
        return true;
    }

    void FGameTextInput::HandleComposition(HWND Window, wchar_t Character, LPARAM Flags) {
        const HIMC Context{ImmGetContext(Window)};
        if (Context == nullptr) {
            return;
        }

        if (Flags & GCS_RESULTSTR) {
            const std::wstring Result{ReadImeString(Context, GCS_RESULTSTR)};
            ClearComposition();
            if (!Result.empty()) {
                ReplaceSelection(Result);
            }
        }

        if (Flags & GCS_COMPSTR) {
            mComposition = ReadImeString(Context, GCS_COMPSTR);
            mComposing = !mComposition.empty();
        } else if (Flags & CS_INSERTCHAR) {
            mComposition.assign(1, Character);
            mComposing = true;
        } else if (Flags == 0) {
            ClearComposition();
        }

        if (mComposing) {
            const LONG Caret{Flags & (GCS_COMPSTR | GCS_CURSORPOS) ? ImmGetCompositionStringW(Context, GCS_CURSORPOS, nullptr, 0) : IMM_ERROR_NODATA};
            mCompositionCaret = Caret >= 0 ? static_cast<std::size_t>(Caret) : (Flags & CS_NOMOVECARET ? 0 : mComposition.size());
            mCaretMovedAt = GetTickCount64();
        }
        ImmReleaseContext(Window, Context);
    }

    void FGameTextInput::FinishComposition(HWND Window, DWORD Action) {
        if (!mComposing) {
            return;
        }

        const HIMC Context{ImmGetContext(Window)};
        if (Context != nullptr) {
            ImmNotifyIME(Context, NI_COMPOSITIONSTR, Action, 0);
            ImmReleaseContext(Window, Context);
        }
        ClearComposition();
    }

    void FGameTextInput::ClearComposition() {
        mComposing = false;
        mComposition.clear();
        mCompositionCaret = 0;
    }

    void FGameTextInput::PositionCandidate(HWND Window, DWORD Candidates) const {
        const HIMC Context{ImmGetContext(Window)};
        if (Context == nullptr) {
            return;
        }

        for (DWORD Index{}; Candidates != 0; ++Index, Candidates >>= 1) {
            if (Candidates & 1u) {
                CANDIDATEFORM Form{Index, CFS_CANDIDATEPOS, mCandidatePosition, {}};
                ImmSetCandidateWindow(Context, &Form);
            }
        }
        ImmReleaseContext(Window, Context);
    }

    void FGameTextInput::SetCaret(std::size_t Position, bool ExtendSelection) {
        mCaret = Position;
        if (!ExtendSelection) {
            mAnchor = Position;
        }
        mCaretMovedAt = GetTickCount64();
        mHighSurrogate = {};
    }

    std::size_t FGameTextInput::GetSelectionCapacity() const {
        const auto [Start, End]{std::minmax(mCaret, mAnchor)};
        const std::wstring_view Text{mText};
        return mCapacity - CountCharacters(Text.substr(0, Start)) - CountCharacters(Text.substr(End));
    }

    void FGameTextInput::ReplaceSelection(std::wstring_view Text) {
        const auto [Start, End]{std::minmax(mCaret, mAnchor)};
        const std::size_t Length{GetInputLength(Text, GetSelectionCapacity())};
        if (Text.empty() || Length > 0) {
            mText.replace(Start, End - Start, Text.substr(0, Length));
            SetCaret(Start + Length);
        }
    }

    void FGameTextInput::Draw(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Field, float Scale, const Core::FString& Placeholder, HWND Window, const Renderer::FRenderer& TextRenderer, bool Focused, bool Clicked, float MouseX) {
        if (Clicked) {
            FinishComposition(Window, CPS_COMPLETE);
        }

        const auto [SelectionStart, SelectionEnd]{std::minmax(mCaret, mAnchor)};
        const std::size_t CompositionLength{GetInputLength(mComposition, GetSelectionCapacity())};
        std::wstring Display{mText};
        std::size_t Caret{mCaret};
        if (CompositionLength > 0) {
            Display.replace(SelectionStart, SelectionEnd - SelectionStart, std::wstring_view{mComposition}.substr(0, CompositionLength));
            const std::size_t CompositionCaret{std::min(mCompositionCaret, CompositionLength)};
            const bool InsideSurrogate{CompositionCaret > 0 && CompositionCaret < CompositionLength && IS_LOW_SURROGATE(mComposition[CompositionCaret])};
            Caret = SelectionStart + CompositionCaret - InsideSurrogate;
        }

        const float Padding{15.0f * Scale};
        const float FontSize{20.0f * Scale};
        const Engine::FWidgetRect TextRect{Field.mX + Padding, Field.mY, Field.mWidth - 2.0f * Padding, Field.mHeight};
        DrawList.AddSolidRect(Field, Ink, 4);
        DrawList.AddSolidRect({Field.mX, Field.mY + Field.mHeight - 2.0f * Scale, Field.mWidth, 2.0f * Scale}, Focused ? Gold : Line, 5);

        const std::wstring_view DisplayView{Display};
        const auto Text{ToUtf8(DisplayView)};
        float VisibleLeft{};
        const auto Offsets{TextRenderer.GetViewportLineCaretOffsets(Text, VisibleLeft)};
        const std::size_t CaretIndex{CountCharacters(DisplayView.substr(0, Caret))};
        const float AvailableWidth{std::max(0.0f, TextRect.mWidth / FontSize - 0.3f)};
        const auto First{std::lower_bound(Offsets.begin(), Offsets.begin() + CaretIndex + 1, Offsets[CaretIndex] - AvailableWidth)};
        const auto Last{std::upper_bound(First, Offsets.end(), *First + AvailableWidth)};
        const std::size_t FirstIndex{static_cast<std::size_t>(First - Offsets.begin())};
        const std::size_t LastIndex{static_cast<std::size_t>(Last - Offsets.begin() - 1)};

        std::size_t FirstPosition{};
        for (std::size_t Index{}; Index < FirstIndex; ++Index) {
            FirstPosition = NextCharacter(DisplayView, FirstPosition);
        }
        std::size_t LastPosition{FirstPosition};
        for (std::size_t Index{FirstIndex}; Index < LastIndex; ++Index) {
            LastPosition = NextCharacter(DisplayView, LastPosition);
        }

        if (Clicked) {
            std::size_t Position{FirstPosition};
            for (std::size_t Index{FirstIndex}; Index < LastIndex; ++Index) {
                const float Midpoint{TextRect.mX + ((Offsets[Index] + Offsets[Index + 1]) * 0.5f - *First) * FontSize};
                if (MouseX < Midpoint) {
                    break;
                }
                Position = NextCharacter(DisplayView, Position);
            }
            SetCaret(Position, GetKeyState(VK_SHIFT) < 0);
            Caret = mCaret;
        }

        if (Text.empty()) {
            DrawList.AddText(TextRect, Placeholder, FontSize, Muted, Engine::EWidgetHorizontalAlignment::Left, Engine::EWidgetVerticalAlignment::Center, 6);
        } else {
            Core::FString VisibleText{Text};
            if (FirstPosition != 0 || LastPosition != Display.size()) {
                VisibleText = ToUtf8(DisplayView.substr(FirstPosition, LastPosition - FirstPosition));
                TextRenderer.GetViewportLineCaretOffsets(VisibleText, VisibleLeft);
            }
            const Engine::FWidgetRect GlyphRect{TextRect.mX + VisibleLeft * FontSize, TextRect.mY, TextRect.mWidth, TextRect.mHeight};
            DrawList.AddText(GlyphRect, VisibleText, FontSize, Cream, Engine::EWidgetHorizontalAlignment::Left, Engine::EWidgetVerticalAlignment::Center, 6);
        }

        if (!Focused) {
            return;
        }

        const auto GetPositionX{[&](std::size_t Position) {
            const std::size_t Index{std::clamp(CountCharacters(DisplayView.substr(0, Position)), FirstIndex, LastIndex)};
            return TextRect.mX + (Offsets[Index] - *First) * FontSize;
        }};
        const float LineTop{TextRect.mY + (TextRect.mHeight - FontSize) * 0.5f};
        const float StartX{GetPositionX(std::min(mCaret, mAnchor))};
        if (CompositionLength > 0) {
            const float EndX{GetPositionX(SelectionStart + CompositionLength)};
            DrawList.AddSolidRect({StartX, LineTop + FontSize + Scale, EndX - StartX, Scale}, Gold, 7);
        } else if (mCaret != mAnchor) {
            const float EndX{GetPositionX(std::max(mCaret, mAnchor))};
            DrawList.AddSolidRect({StartX, LineTop - 2.0f * Scale, EndX - StartX, FontSize + 4.0f * Scale}, Selection, 5);
        }

        const float CaretX{GetPositionX(Caret)};
        const POINT CandidatePosition{static_cast<LONG>(std::lround(CaretX)), static_cast<LONG>(std::lround(LineTop + FontSize + 4.0f * Scale))};
        if (CandidatePosition.x != mCandidatePosition.x || CandidatePosition.y != mCandidatePosition.y) {
            mCandidatePosition = CandidatePosition;
            if (mComposing) {
                PositionCandidate(Window, 1);
            }
        }

        const UINT BlinkTime{GetCaretBlinkTime()};
        if (mComposing || BlinkTime == 0 || BlinkTime == INFINITE || (GetTickCount64() - mCaretMovedAt) / BlinkTime % 2 == 0) {
            DrawList.AddSolidRect({CaretX, LineTop - 2.0f * Scale, std::max(1.0f, 1.5f * Scale), FontSize + 4.0f * Scale}, BrightGold, 7);
        }
    }

}
