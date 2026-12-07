#include "FGameMenu.h"
#include "Core/FAtomicFileWriter.h"
#include "Engine/Audio/FAudioSystem.h"
#include "Engine/FGameViewportClient.h"
#include "RenderCore/FShadowSettings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <sstream>
#include <utility>

using namespace Engine;
using namespace Game;

namespace {

    using EPage = FGameMenu::EPage;
    using EAction = FGameMenu::EAction;

    const FVector4 Panel{0.088f, 0.084f, 0.092f, 0.99f};
    const FVector4 Rail{0.117f, 0.105f, 0.102f, 1.0f};
    const FVector4 Field{0.155f, 0.139f, 0.145f, 1.0f};
    const FVector4 Hover{0.247f, 0.194f, 0.163f, 1.0f};
    const FVector4 Edge{0.310f, 0.250f, 0.223f, 1.0f};
    const FVector4 Gold{0.952f, 0.733f, 0.394f, 1.0f};
    const FVector4 BrightGold{1.0f, 0.823f, 0.522f, 1.0f};
    const FVector4 Cream{0.980f, 0.929f, 0.827f, 1.0f};
    const FVector4 Muted{0.772f, 0.722f, 0.670f, 1.0f};
    const FVector4 Ink{0.073f, 0.058f, 0.051f, 1.0f};

    constexpr std::array Resolutions{FGameResolution{960, 540}, FGameResolution{1280, 720}, FGameResolution{1600, 900}, FGameResolution{1920, 1080}, FGameResolution{1920, 1200}, FGameResolution{2560, 1440}, FGameResolution{3440, 1440}, FGameResolution{3840, 2160}};
    constexpr std::array FrameLimits{0, 30, 60, 90, 120, 144, 165, 240};
    constexpr std::array<const char*, 2> SwitchLabels{"끔", "켬"};
    constexpr std::array<const char*, 8> FrameLimitLabels{"제한 없음", "30 FPS", "60 FPS", "90 FPS", "120 FPS", "144 FPS", "165 FPS", "240 FPS"};
    constexpr std::array<const char*, 5> TextureLabels{"삼선형", "이방성 2x", "이방성 4x", "이방성 8x", "이방성 16x"};
    constexpr std::array<const char*, 3> ShadowLabels{"하드 섀도", "PCF", "PCSS"};
    constexpr std::array<const char*, 3> KernelLabels{"3 x 3", "5 x 5", "7 x 7"};
    constexpr std::array<const char*, 5> CascadeLabels{"장면 기본값", "1", "2", "3", "4"};
    constexpr std::array<const char*, 6> PageLabels{"게임 메뉴", "화면", "그래픽", "그림자", "오디오", "조작"};

    struct FOption {
        EPage mPage{};
        const char* mKey{};
        const char* mLabel{};
        Int32 FGameSettings::*mValue{};
        std::span<const char* const> mChoices{};
        Int32 mMinimum{};
        Int32 mMaximum{};
        Int32 mStep{1};
        const char* mSuffix{"%"};
    };

    struct FWindowResolutionChoice {
        std::pair<Uint64, Uint32> mOrder{};
        Int32 mIndex{};
    };

    constexpr FOption Options[]{
        {EPage::Display, "VSync", "수직 동기화 (VSync)", &FGameSettings::mVSync, SwitchLabels},
        {EPage::Display, "FrameLimit", "최대 프레임", &FGameSettings::mFrameLimit, FrameLimitLabels},
        {EPage::Display, "Brightness", "밝기", &FGameSettings::mBrightness, {}, 60, 150, 5},
        {EPage::Display, "ShowFps", "FPS 표시", &FGameSettings::mShowFps, SwitchLabels},
        {EPage::Graphics, "RenderScale", "렌더링 해상도 비율", &FGameSettings::mRenderScale, {}, 50, 100, 5},
        {EPage::Graphics, "TextureFilter", "텍스처 필터링", &FGameSettings::mTextureFilter, TextureLabels},
        {EPage::Graphics, "FXAA", "계단 현상 완화 (FXAA)", &FGameSettings::mFXAA, SwitchLabels},
        {EPage::Graphics, "DepthOfField", "피사계 심도", &FGameSettings::mDepthOfField, SwitchLabels},
        {EPage::Graphics, "Fog", "높이 안개", &FGameSettings::mFog, SwitchLabels},
        {EPage::Graphics, "MeshLod", "거리별 메시 디테일 (LOD)", &FGameSettings::mMeshLod, SwitchLabels},
        {EPage::Graphics, "OcclusionCulling", "가려진 오브젝트 제외 (HZB)", &FGameSettings::mOcclusionCulling, SwitchLabels},
        {EPage::Graphics, "DepthPrepass", "깊이 사전 패스", &FGameSettings::mDepthPrepass, SwitchLabels},
        {EPage::Graphics, "SkinCache", "GPU 스키닝 캐시", &FGameSettings::mSkinCache, SwitchLabels},
        {EPage::Shadows, "Shadows", "동적 그림자", &FGameSettings::mShadows, SwitchLabels},
        {EPage::Shadows, "ShadowFilter", "그림자 필터", &FGameSettings::mShadowFilter, ShadowLabels},
        {EPage::Shadows, "PcfKernel", "PCF 샘플 격자", &FGameSettings::mPcfKernel, KernelLabels},
        {EPage::Shadows, "PcssRadius", "PCSS 최대 반경 (텍셀)", &FGameSettings::mPcssRadius, {}, 4, 64, 4, ""},
        {EPage::Shadows, "Cascades", "방향광 캐스케이드 수", &FGameSettings::mCascades, CascadeLabels},
        {EPage::Shadows, "ShadowCache", "정적 그림자 캐시", &FGameSettings::mShadowCache, SwitchLabels},
        {EPage::Shadows, "FarShadowUpdates", "원거리 그림자 갱신 최적화", &FGameSettings::mFarShadowUpdates, SwitchLabels},
        {EPage::Shadows, "ShadowLightCulling", "화면 밖 광원 그림자 제외", &FGameSettings::mShadowLightCulling, SwitchLabels},
        {EPage::Audio, "MasterVolume", "전체 볼륨", &FGameSettings::mMasterVolume, {}, 0, 100, 1},
        {EPage::Audio, "MusicVolume", "배경음악", &FGameSettings::mMusicVolume, {}, 0, 100, 1},
        {EPage::Audio, "EffectsVolume", "효과음", &FGameSettings::mEffectsVolume, {}, 0, 100, 1},
        {EPage::Audio, "Mute", "음소거", &FGameSettings::mMute, SwitchLabels},
        {EPage::Controls, "MouseSensitivity", "마우스 감도", &FGameSettings::mMouseSensitivity, {}, 25, 250, 5},
        {EPage::Controls, "InvertMouseY", "마우스 상하 반전", &FGameSettings::mInvertMouseY, SwitchLabels}
    };

    Int32 Cycle(Int32 Current, Int32 Direction, Int32 Count) {
        return (Current + Direction + Count) % Count;
    }

    bool GetDisplayMonitor(HWND Window, MONITORINFO& Monitor) {
        Monitor.cbSize = sizeof(Monitor);
        return GetMonitorInfoW(MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST), &Monitor) != FALSE;
    }

    LONG_PTR GetDisplayStyle(LONG_PTR Style, bool Borderless) {
        return (Style & ~(WS_OVERLAPPEDWINDOW | WS_POPUP | WS_MAXIMIZE | WS_MINIMIZE)) | (Borderless ? WS_POPUP : WS_OVERLAPPEDWINDOW);
    }

    FGameResolution GetWindowResolutionLimit(HWND Window, LONG_PTR Style, const RECT& WorkArea, RECT& Frame) {
        if (!AdjustWindowRectExForDpi(&Frame, static_cast<DWORD>(Style), FALSE, static_cast<DWORD>(GetWindowLongPtrW(Window, GWL_EXSTYLE)), GetDpiForWindow(Window))) {
            return {};
        }

        const LONG Width{WorkArea.right - WorkArea.left - (Frame.right - Frame.left)};
        const LONG Height{WorkArea.bottom - WorkArea.top - (Frame.bottom - Frame.top)};
        return {static_cast<Uint32>(std::max(0L, Width)), static_cast<Uint32>(std::max(0L, Height))};
    }

    FGameResolution FitWindowResolution(const FGameResolution& Resolution, const FGameResolution& Limit) {
        const double Scale{std::min({1.0, static_cast<double>(Limit.mWidth) / Resolution.mWidth, static_cast<double>(Limit.mHeight) / Resolution.mHeight})};
        return {static_cast<Uint32>(std::max(1L, std::lround(Resolution.mWidth * Scale))), static_cast<Uint32>(std::max(1L, std::lround(Resolution.mHeight * Scale)))};
    }

    std::pair<Uint64, Uint32> GetResolutionOrder(const FGameResolution& Resolution) {
        return {static_cast<Uint64>(Resolution.mWidth) * Resolution.mHeight, Resolution.mWidth};
    }

    Int32 SelectWindowResolution(const FGameResolution& Current, const FGameResolution& Limit, Int32 Direction) {
        std::array<FWindowResolutionChoice, Resolutions.size()> Choices{};
        for (Int32 Index{}; Index < static_cast<Int32>(Choices.size()); ++Index) {
            Choices[Index] = {GetResolutionOrder(FitWindowResolution(Resolutions[Index], Limit)), Index};
        }

        std::ranges::sort(Choices, {}, &FWindowResolutionChoice::mOrder);
        const auto CurrentOrder{GetResolutionOrder(Current)};

        if (Direction > 0) {
            const auto Next{std::ranges::upper_bound(Choices, CurrentOrder, {}, &FWindowResolutionChoice::mOrder)};
            return Next == Choices.end() ? Choices.front().mIndex : Next->mIndex;
        }

        const auto Previous{std::ranges::lower_bound(Choices, CurrentOrder, {}, &FWindowResolutionChoice::mOrder)};
        return Previous == Choices.begin() ? Choices.back().mIndex : std::prev(Previous)->mIndex;
    }

    void RestoreDisplayWindow(HWND Window, LONG_PTR Style, const WINDOWPLACEMENT& Placement) {
        SetWindowLongPtrW(Window, GWL_STYLE, Style);
        SetWindowPlacement(Window, &Placement);
        SetWindowPos(Window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    const char* ApplyDisplayWindow(HWND Window, const FGameResolution& Resolution, bool Borderless, LONG_PTR OldStyle, const WINDOWPLACEMENT& Placement) {
        MONITORINFO Monitor{};
        if (!GetDisplayMonitor(Window, Monitor)) {
            return "현재 모니터의 화면 정보를 가져올 수 없습니다.";
        }

        const LONG_PTR NewStyle{GetDisplayStyle(OldStyle, Borderless)};
        RECT Bounds{Monitor.rcMonitor};
        if (!Borderless) {
            RECT Frame{};
            const FGameResolution Limit{GetWindowResolutionLimit(Window, NewStyle, Monitor.rcWork, Frame)};
            if (Limit.mWidth == 0 || Limit.mHeight == 0 || Resolution.mWidth == 0 || Resolution.mHeight == 0) {
                return "현재 모니터에서 게임 창의 크기를 계산할 수 없습니다.";
            }

            const FGameResolution Fitted{FitWindowResolution(Resolution, Limit)};
            const LONG Width{static_cast<LONG>(Fitted.mWidth) + Frame.right - Frame.left};
            const LONG Height{static_cast<LONG>(Fitted.mHeight) + Frame.bottom - Frame.top};
            Bounds.left = Monitor.rcWork.left + (Monitor.rcWork.right - Monitor.rcWork.left - Width) / 2;
            Bounds.top = Monitor.rcWork.top + (Monitor.rcWork.bottom - Monitor.rcWork.top - Height) / 2;
            Bounds.right = Bounds.left + Width;
            Bounds.bottom = Bounds.top + Height;
        }

        if (IsZoomed(Window) || IsIconic(Window)) {
            ShowWindow(Window, SW_RESTORE);
        }

        SetLastError(ERROR_SUCCESS);
        if (SetWindowLongPtrW(Window, GWL_STYLE, NewStyle) == 0 && GetLastError() != ERROR_SUCCESS) {
            RestoreDisplayWindow(Window, OldStyle, Placement);
            return "Windows에서 화면 모드를 변경할 수 없습니다.";
        }

        if (!SetWindowPos(Window, nullptr, Bounds.left, Bounds.top, Bounds.right - Bounds.left, Bounds.bottom - Bounds.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED)) {
            RestoreDisplayWindow(Window, OldStyle, Placement);
            return "Windows에서 게임 창의 크기와 위치를 변경할 수 없습니다.";
        }

        return nullptr;
    }

    void ResetPage(FGameSettings& Settings, EPage Page) {
        const FGameSettings Defaults{};
        for (const auto& Option : Options) {
            if (Option.mPage == Page) {
                Settings.*Option.mValue = Defaults.*Option.mValue;
            }
        }
    }

    void ApplyPreset(FGameSettings& Settings, Int32 Preset) {
        ResetPage(Settings, EPage::Graphics);
        ResetPage(Settings, EPage::Shadows);
        if (Preset == 0) {
            Settings.mRenderScale = 65;
            Settings.mDepthOfField = 0;
            Settings.mFog = 0;
            Settings.mShadowFilter = 0;
            Settings.mCascades = 2;
        } else if (Preset == 2) {
            Settings.mTextureFilter = 4;
            Settings.mShadowFilter = 2;
            Settings.mFarShadowUpdates = 0;
        }
    }

}

bool FGameDisplayMode::operator==(const FGameDisplayMode& Other) const {
    return mBorderless == Other.mBorderless && mResolution == Other.mResolution;
}

void FGameSettings::Load(const std::filesystem::path& Path) {
    std::ifstream File{Path};
    for (Core::FString Line{}; std::getline(File, Line);) {
        std::istringstream Record{Line};
        Core::FString Key{};
        Int32 Value{};
        if (!(Record >> Key >> Value)) {
            continue;
        }

        if (Key == "Borderless") {
            mDisplay.mBorderless = std::clamp(Value, 0, 1);
        } else if (Key == "Resolution") {
            mDisplay.mResolution = std::clamp(Value, 0, static_cast<Int32>(Resolutions.size()) - 1);
        } else {
            const auto Found{std::ranges::find_if(Options, [&Key](const FOption& Option) { return Key == Option.mKey; })};
            if (Found != std::end(Options)) {
                const Int32 Maximum{Found->mChoices.empty() ? Found->mMaximum : static_cast<Int32>(Found->mChoices.size()) - 1};
                this->*Found->mValue = std::clamp(Value, Found->mMinimum, Maximum);
            }
        }
    }
}

bool FGameSettings::Save(const std::filesystem::path& Path, Core::FString& Error) const {
    Core::FAtomicFileWriter File{};
    if (!File.Open(Path, Error)) {
        return false;
    }

    auto& Stream{File.GetStream()};
    Stream << "Borderless " << mDisplay.mBorderless << '\n' << "Resolution " << mDisplay.mResolution << '\n';
    for (const auto& Option : Options) {
        Stream << Option.mKey << ' ' << this->*Option.mValue << '\n';
    }
    return File.Commit(Error);
}

bool FGameSettings::operator==(const FGameSettings& Other) const {
    return mDisplay == Other.mDisplay && std::ranges::all_of(Options, [this, &Other](const FOption& Option) { return this->*Option.mValue == Other.*Option.mValue; });
}

void FGameSettings::ApplyToViewport(FGameViewportClient& Viewport) const {
    Viewport.SetDepthOfFieldShowFlag(mDepthOfField != 0);
    Viewport.SetGraphicsSettings(mRenderScale / 100.0f, 100.0f / mBrightness, mFXAA != 0, mFog != 0, mShadows != 0);
}

void FGameSettings::ApplyToInput(Core::FInput& Input) const {
    const float Sensitivity{mMouseSensitivity / 100.0f};
    Input.SetGameMouseScale({Sensitivity, mInvertMouseY ? -Sensitivity : Sensitivity});
}

void FGameSettings::ApplyAudio() const {
    FAudioSystem::Get().SetMixVolumes(mMute ? 0.0f : mMasterVolume / 100.0f, mMusicVolume / 100.0f, mEffectsVolume / 100.0f);
}

RenderCore::FShadowSettings FGameSettings::GetShadows(RenderCore::FShadowSettings Shadows) const {
    Shadows.mFilter = static_cast<RenderCore::EShadowFilter>(mShadowFilter);
    Shadows.mPCFSize = static_cast<Uint32>(3 + mPcfKernel * 2);
    Shadows.mPCSSMaxFilterTexels = static_cast<float>(mPcssRadius);
    Shadows.mCascadeOverride = static_cast<Uint32>(mCascades);
    Shadows.mCacheWholeSceneShadows = mShadowCache != 0;
    Shadows.mThrottleFarCascades = mFarShadowUpdates != 0;
    Shadows.mSkipUnseenLights = mShadowLightCulling != 0;
    return Shadows;
}

FGameResolution Game::GetGameResolution(Int32 Index) {
    return Resolutions[std::clamp(Index, 0, static_cast<Int32>(Resolutions.size()) - 1)];
}

Int32 Game::FindGameResolutionIndex(const FVector2& Size) {
    const auto Found{std::ranges::find_if(Resolutions, [&Size](const FGameResolution& Resolution) {
        return Size.x == static_cast<float>(Resolution.mWidth) && Size.y == static_cast<float>(Resolution.mHeight);
    })};
    return Found == Resolutions.end() ? -1 : static_cast<Int32>(Found - Resolutions.begin());
}

Int32 Game::GetGameFrameLimit(Int32 Index) {
    return FrameLimits[std::clamp(Index, 0, static_cast<Int32>(FrameLimits.size()) - 1)];
}

bool FGameDisplayPreview::Apply(HWND Window, const FGameResolution& Resolution, bool Borderless) {
    WINDOWPLACEMENT Placement{};
    Placement.length = sizeof(Placement);
    const LONG_PTR Style{GetWindowLongPtrW(Window, GWL_STYLE)};
    return GetWindowPlacement(Window, &Placement) && ApplyDisplayWindow(Window, Resolution, Borderless, Style, Placement) == nullptr;
}

bool FGameDisplayPreview::Begin(HWND Window, const FGameDisplayMode& Mode, Core::FString& Error) {
    mPlacement.length = sizeof(WINDOWPLACEMENT);
    mStyle = GetWindowLongPtrW(Window, GWL_STYLE);
    if (!GetWindowPlacement(Window, &mPlacement)) {
        Error = "현재 화면 설정을 확인할 수 없습니다.";
        return false;
    }

    if (const char* Failure{ApplyDisplayWindow(Window, GetGameResolution(Mode.mResolution), Mode.mBorderless != 0, mStyle, mPlacement)}; Failure != nullptr) {
        Error = Failure;
        return false;
    }

    mDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{12};
    return true;
}

void FGameDisplayPreview::Keep() {
    mDeadline = {};
}

void FGameDisplayPreview::Revert(HWND Window) {
    if (IsActive()) {
        RestoreDisplayWindow(Window, mStyle, mPlacement);
        Keep();
    }
}

bool FGameDisplayPreview::IsActive() const {
    return mDeadline != std::chrono::steady_clock::time_point{};
}

bool FGameDisplayPreview::IsExpired() const {
    return IsActive() && std::chrono::steady_clock::now() >= mDeadline;
}

Int32 FGameDisplayPreview::GetRemainingSeconds() const {
    if (!IsActive()) {
        return 0;
    }
    const auto Remaining{std::chrono::ceil<std::chrono::seconds>(mDeadline - std::chrono::steady_clock::now()).count()};
    return static_cast<Int32>(std::max<std::chrono::seconds::rep>(1, Remaining));
}

void FGameMenu::Open(bool InGame, const FGameDisplayMode& Display, ESurface Surface) {
    mOpen = true;
    mInGame = InGame;
    mPage = InGame ? EPage::Home : EPage::Display;
    mSurface = Surface;
    mConfirmation = EAction::None;
    mDisplayDraft = Display;
    mStatus.clear();
    mPointerReady = false;
    mUsingFocus = false;
    mControlCount = 0;
    mFocus = 0;
    mDrag = -1;
}

void FGameMenu::Close() {
    mOpen = false;
}

bool FGameMenu::IsOpen() const {
    return mOpen;
}

bool FGameMenu::Back() {
    if (mConfirmation != EAction::None) {
        mConfirmation = EAction::None;
        mControlCount = 0;
        return false;
    }
    return true;
}

const FGameDisplayMode& FGameMenu::GetDisplayDraft() const {
    return mDisplayDraft;
}

void FGameMenu::ResetDisplayDraft(const FGameDisplayMode& Display) {
    mDisplayDraft = Display;
    mControlCount = 0;
    mFocus = 0;
}

void FGameMenu::SetStatus(Core::FString Status) {
    mStatus = std::move(Status);
}

void FGameMenu::UpdateInput(const Core::FInput& Input, const FVector2& Size, const FVector2& Mouse, float DeltaTime) {
    mClicked = false;
    mActivate = false;
    mMouseDown = false;
    mDirection = 0;
    if (!mPointerReady) {
        mPointer = Mouse.x >= 0.0f && Mouse.y >= 0.0f && Mouse.x < Size.x && Mouse.y < Size.y ? Mouse : Size * 0.5f;
        mLastMouse = Mouse;
        mPointerReady = true;
        return;
    }
    if (!Input.IsFocused()) {
        mDrag = -1;
        mPointerReady = false;
        return;
    }

    Index_t Pad{};
    while (Pad < Core::FInput::MaxGamepads && !Input.GetGamepadState(Pad).Connected) {
        ++Pad;
    }
    const auto Pressed{[&Input, Pad](Core::EGamepadButton Button) { return Input.WasGamepadButtonPressed(Pad, Button); }};
    const bool MouseClick{Input.WasPressed(Core::EKey::MouseLeft)};
    mMouseDown = Input.IsDown(Core::EKey::MouseLeft);
    if (Mouse.x != mLastMouse.x || Mouse.y != mLastMouse.y || MouseClick) {
        mPointer = Mouse;
        mUsingFocus = false;
    }
    mLastMouse = Mouse;

    const Core::FGamepadState PadState{Input.GetGamepadState(Pad)};
    const FVector2 Stick{PadState.LeftStick + PadState.RightStick};
    if (std::abs(Stick.x) > 0.16f || std::abs(Stick.y) > 0.16f) {
        mPointer.x += std::clamp(Stick.x, -1.0f, 1.0f) * 770.0f * mScale * DeltaTime;
        mPointer.y -= std::clamp(Stick.y, -1.0f, 1.0f) * 770.0f * mScale * DeltaTime;
        mUsingFocus = false;
    }
    mPointer.x = std::clamp(mPointer.x, 0.0f, std::max(0.0f, Size.x - 1.0f));
    mPointer.y = std::clamp(mPointer.y, 0.0f, std::max(0.0f, Size.y - 1.0f));

    const bool Previous{Input.WasPressed(Core::EKey::Up) || Pressed(Core::EGamepadButton::DpadUp) || (Input.IsDown(Core::EKey::Shift) && Input.WasPressed(Core::EKey::Tab))};
    const bool Next{Input.WasPressed(Core::EKey::Down) || Pressed(Core::EGamepadButton::DpadDown) || (!Input.IsDown(Core::EKey::Shift) && Input.WasPressed(Core::EKey::Tab))};
    if (Previous || Next) {
        mFocus = mUsingFocus && mControlCount > 0 ? Cycle(std::min(mFocus, mControlCount - 1), Previous ? -1 : 1, mControlCount) : 0;
        mUsingFocus = true;
    }
    mDirection = static_cast<Int32>(Input.WasPressed(Core::EKey::Right) || Pressed(Core::EGamepadButton::DpadRight)) - static_cast<Int32>(Input.WasPressed(Core::EKey::Left) || Pressed(Core::EGamepadButton::DpadLeft));
    const bool Confirm{Input.WasPressed(Core::EKey::Enter) || Pressed(Core::EGamepadButton::South)};
    const bool MouseInside{Mouse.x >= 0.0f && Mouse.y >= 0.0f && Mouse.x < Size.x && Mouse.y < Size.y};
    mClicked = (MouseClick && MouseInside) || (!mUsingFocus && Confirm);
    mActivate = mUsingFocus && Confirm;
    if (!mMouseDown || !MouseInside) {
        mDrag = -1;
    }
}

FGameMenu::EAction FGameMenu::Draw(FWidgetDrawList& DrawList, const FVector2& Size, const FVector2& Mouse, const Core::FInput& Input, float DeltaTime, FGameSettings& Settings, bool Online, bool CanReturnToTitle, Int32 PreviewSeconds, HWND Window) {
    mScale = std::min(Size.x / 1040.0f, Size.y / 650.0f);
    mOrigin = {(Size.x - 1000.0f * mScale) * 0.5f, (Size.y - 620.0f * mScale) * 0.5f};
    UpdateInput(Input, Size, Mouse, std::clamp(DeltaTime, 0.0f, 0.05f));
    mControlCount = 0;
    mAction = EAction::None;

    DrawList.AddSolidRect({0.0f, 0.0f, Size.x, Size.y}, {0.025f, 0.022f, 0.028f, 0.7f}, 0);
    Fill(DrawList, {0.0f, 0.0f, 1000.0f, 620.0f}, Panel, 1);
    Fill(DrawList, {0.0f, 0.0f, 218.0f, 620.0f}, Rail, 2);
    Fill(DrawList, {0.0f, 0.0f, 1000.0f, 3.0f}, Gold, 3);
    Fill(DrawList, {217.0f, 3.0f, 1.0f, 617.0f}, Edge, 3);

    if (PreviewSeconds > 0 || mConfirmation != EAction::None) {
        const EAction Action{DrawConfirmation(DrawList, PreviewSeconds)};
        DrawCursor(DrawList);
        return Action;
    }

    const bool Playing{mInGame && !Online};
    Label(DrawList, {23.0f, 22.0f, 178.0f, 38.0f}, mInGame ? "게임 메뉴" : "설정", 28.0f, Cream);
    Label(DrawList, {23.0f, 64.0f, 178.0f, 32.0f}, Playing ? "일시 정지" : mInGame ? "멀티플레이 진행 중" : "메인 메뉴", 17.0f, Muted);
    if (Button(DrawList, {20.0f, 117.0f, 178.0f, 46.0f}, mInGame ? "계속하기" : "돌아가기", true)) {
        mAction = EAction::Close;
    }

    for (Int32 Index{1}; Index < static_cast<Int32>(PageLabels.size()); ++Index) {
        const auto Page{static_cast<EPage>(Index)};
        if (Button(DrawList, {20.0f, 185.0f + (Index - 1) * 49.0f, 178.0f, 42.0f}, PageLabels[Index], mPage == Page)) {
            mPage = Page;
            mStatus.clear();
            mDrag = -1;
        }
    }

    if (mInGame && CanReturnToTitle && Button(DrawList, {20.0f, 486.0f, 178.0f, 42.0f}, Online ? "방 나가기" : "메인 메뉴로")) {
        mConfirmation = EAction::ReturnToTitle;
        mFocus = 0;
    }
    if (Button(DrawList, {20.0f, 537.0f, 178.0f, 42.0f}, mSurface == ESurface::GameWindow ? "게임 종료" : "플레이 종료")) {
        mConfirmation = EAction::Quit;
        mFocus = 0;
    }

    Label(DrawList, {255.0f, 24.0f, 700.0f, 52.0f}, PageLabels[static_cast<std::size_t>(mPage)], 37.0f, Cream);
    Fill(DrawList, {255.0f, 84.0f, 708.0f, 1.0f}, Edge, 3);
    if (mPage == EPage::Home) {
        const Core::FString Message{Playing ? "메뉴를 닫으면 게임을 계속합니다." : "메뉴를 보는 동안에도 경기가 진행됩니다."};
        Label(DrawList, {255.0f, 116.0f, 700.0f, 48.0f}, Message, 24.0f, Muted);
    } else {
        DrawSettings(DrawList, Settings, Size, Window);
    }

    Label(DrawList, {255.0f, 552.0f, 708.0f, 29.0f}, mStatus, 17.0f, Gold);
    Label(DrawList, {255.0f, 583.0f, 708.0f, 25.0f}, "Esc / B 뒤로     Tab / 방향키 선택     Enter / A 확인", 16.0f, Muted);
    DrawCursor(DrawList);
    return mAction;
}

void FGameMenu::DrawSettings(FWidgetDrawList& DrawList, FGameSettings& Settings, const FVector2& Size, HWND Window) {
    float Y{102.0f};
    const FGameResolution CurrentResolution{static_cast<Uint32>(Size.x), static_cast<Uint32>(Size.y)};
    FGameResolution TargetResolution{CurrentResolution};
    const bool HasWindow{Window != nullptr};
    if (mPage == EPage::Display && mSurface == ESurface::GameWindow) {
        const Int32 ModeChange{Selector(DrawList, Y, "화면 모드", mDisplayDraft.mBorderless ? "테두리 없는 전체 화면" : "창 모드")};
        mDisplayDraft.mBorderless = Cycle(mDisplayDraft.mBorderless, ModeChange, 2);
        if (ModeChange != 0) {
            mStatus.clear();
        }
        Y += 43.0f;
    }

    if (mPage == EPage::Display && HasWindow && !mDisplayDraft.mBorderless) {
        MONITORINFO Monitor{};
        RECT Frame{};
        FGameResolution Limit{Resolutions.back()};
        if (GetDisplayMonitor(Window, Monitor)) {
            const FGameResolution MonitorLimit{GetWindowResolutionLimit(Window, GetDisplayStyle(GetWindowLongPtrW(Window, GWL_STYLE), false), Monitor.rcWork, Frame)};
            if (MonitorLimit.mWidth != 0 && MonitorLimit.mHeight != 0) {
                Limit = MonitorLimit;
            }
        }

        if (mDisplayDraft.mResolution >= 0) {
            TargetResolution = FitWindowResolution(GetGameResolution(mDisplayDraft.mResolution), Limit);
        }
        const Int32 Change{Selector(DrawList, Y, "창 해상도", std::format("{} x {}", TargetResolution.mWidth, TargetResolution.mHeight))};
        if (Change != 0) {
            mDisplayDraft.mResolution = SelectWindowResolution(TargetResolution, Limit, Change);
            TargetResolution = FitWindowResolution(GetGameResolution(mDisplayDraft.mResolution), Limit);
            mStatus.clear();
        }
        Y += 43.0f;
    } else if (mPage == EPage::Graphics) {
        Label(DrawList, {255.0f, Y, 340.0f, 38.0f}, "그래픽 프리셋", 21.0f, Cream);
        constexpr std::array<const char*, 3> Presets{"성능", "기본", "고품질"};
        for (Int32 Index{}; Index < static_cast<Int32>(Presets.size()); ++Index) {
            if (Button(DrawList, {625.0f + Index * 115.0f, Y, 108.0f, 38.0f}, Presets[Index])) {
                ApplyPreset(Settings, Index);
            }
        }
        Y += 43.0f;
    }

    for (const auto& Option : Options) {
        if (Option.mPage != mPage) {
            continue;
        }
        if ((mSurface != ESurface::GameWindow && (Option.mValue == &FGameSettings::mFrameLimit || Option.mValue == &FGameSettings::mTextureFilter)) || (mSurface == ESurface::EditorViewport && Option.mValue == &FGameSettings::mVSync)) {
            continue;
        }
        Int32& Value{Settings.*Option.mValue};
        if (Option.mChoices.empty()) {
            Value = Slider(DrawList, Y, Option.mLabel, Value, Option.mMinimum, Option.mMaximum, Option.mStep, Option.mSuffix);
        } else {
            const Int32 Change{Selector(DrawList, Y, Option.mLabel, Option.mChoices[Value])};
            Value = Cycle(Value, Change, static_cast<Int32>(Option.mChoices.size()));
        }
        Y += 43.0f;
    }

    if (mPage == EPage::Display) {
        Label(DrawList, {255.0f, Y + 12.0f, 350.0f, 38.0f}, std::format("현재 출력 {} x {}", static_cast<Int32>(Size.x), static_cast<Int32>(Size.y)), 18.0f, Muted);
        const bool ResolutionChanged{TargetResolution.mWidth != CurrentResolution.mWidth || TargetResolution.mHeight != CurrentResolution.mHeight};
        const bool ModeChanged{mSurface == ESurface::GameWindow && mDisplayDraft.mBorderless != Settings.mDisplay.mBorderless};
        if (HasWindow && (ModeChanged || ResolutionChanged) && Button(DrawList, {745.0f, Y + 12.0f, 218.0f, 38.0f}, "화면 변경 적용", true)) {
            mAction = EAction::PreviewDisplay;
            mFocus = 0;
        }
    } else if (mPage == EPage::Controls) {
        Label(DrawList, {255.0f, 229.0f, 708.0f, 36.0f}, "키보드와 마우스", 22.0f, Gold);
        Label(DrawList, {255.0f, 272.0f, 708.0f, 35.0f}, "WASD 이동   |   마우스 시점   |   Space 점프   |   Shift 달리기", 19.0f, Cream);
        Label(DrawList, {255.0f, 307.0f, 708.0f, 35.0f}, "E 상호작용   |   오른쪽 클릭 조준   |   왼쪽 클릭 발사", 19.0f, Cream);
        Label(DrawList, {255.0f, 372.0f, 708.0f, 36.0f}, "게임패드", 22.0f, Gold);
        Label(DrawList, {255.0f, 415.0f, 708.0f, 35.0f}, "왼쪽 스틱 이동   |   오른쪽 스틱 시점   |   메뉴 버튼 게임 메뉴", 19.0f, Cream);
    } else if (mPage == EPage::Shadows) {
        Label(DrawList, {255.0f, Y + 4.0f, 708.0f, 25.0f}, "PCF 격자와 PCSS 반경은 해당 필터에서 적용됩니다.", 17.0f, Muted);
    }

    if (mPage != EPage::Graphics && Button(DrawList, {805.0f, 509.0f, 158.0f, 35.0f}, "기본값 복원")) {
        ResetPage(Settings, mPage);
        if (mPage == EPage::Display) {
            mDisplayDraft = {};
        }
    }
}

FGameMenu::EAction FGameMenu::DrawConfirmation(FWidgetDrawList& DrawList, Int32 PreviewSeconds) {
    const bool Preview{PreviewSeconds > 0};
    const char* QuitTitle{mSurface == ESurface::GameWindow ? "게임을 종료할까요?" : "플레이를 종료할까요?"};
    const char* Title{Preview ? "화면 변경 확인" : mConfirmation == EAction::Quit ? QuitTitle : "현재 게임에서 나갈까요?"};
    const Core::FString Message{Preview ? std::format("{}초 뒤 이전 화면 설정으로 돌아갑니다.", PreviewSeconds) : "진행 중인 게임에서 나갑니다."};
    Label(DrawList, {265.0f, 172.0f, 685.0f, 64.0f}, Title, 37.0f, Cream, true);
    Label(DrawList, {265.0f, 242.0f, 685.0f, 50.0f}, Message, 22.0f, Muted, true);

    if (Button(DrawList, {376.0f, 331.0f, 207.0f, 49.0f}, Preview ? "되돌리기" : "취소", true)) {
        mConfirmation = EAction::None;
        return Preview ? EAction::RevertDisplay : EAction::None;
    }
    if (Button(DrawList, {634.0f, 331.0f, 207.0f, 49.0f}, Preview ? "변경 유지" : "확인")) {
        const EAction Action{Preview ? EAction::KeepDisplay : mConfirmation};
        mConfirmation = EAction::None;
        return Action;
    }
    return EAction::None;
}

bool FGameMenu::Button(FWidgetDrawList& DrawList, const FWidgetRect& Bounds, const Core::FString& Text, bool Accent) {
    const FWidgetRect Hit{Scale(Bounds)};
    const Int32 Index{mControlCount++};
    const bool Focused{mUsingFocus && mFocus == Index};
    const bool Hovered{!mUsingFocus && Hit.Contains(mPointer.x, mPointer.y)};
    Fill(DrawList, Bounds, Accent ? (Hovered || Focused ? BrightGold : Gold) : (Hovered || Focused ? Hover : Field), 4);
    if (Focused || Hovered) {
        Fill(DrawList, {Bounds.mX, Bounds.mY + Bounds.mHeight - 2.0f, Bounds.mWidth, 2.0f}, Accent ? Ink : Gold, 5);
    }
    Label(DrawList, Bounds, Text, 19.0f, Accent ? Ink : Cream, true);
    return (Hovered && mClicked) || (Focused && mActivate);
}

Int32 FGameMenu::Selector(FWidgetDrawList& DrawList, float Y, const Core::FString& Text, const Core::FString& Value) {
    Label(DrawList, {255.0f, Y, 353.0f, 38.0f}, Text, 21.0f, Cream);
    Fill(DrawList, {671.0f, Y, 246.0f, 38.0f}, Field, 4);
    Label(DrawList, {671.0f, Y, 246.0f, 38.0f}, Value, 19.0f, Gold, true);
    const Int32 Index{mControlCount};
    const bool Previous{Button(DrawList, {625.0f, Y, 40.0f, 38.0f}, "<")};
    const bool Next{Button(DrawList, {923.0f, Y, 40.0f, 38.0f}, ">")};
    if (mUsingFocus && (mFocus == Index || mFocus == Index + 1) && mDirection != 0) {
        return mDirection;
    }
    return static_cast<Int32>(Next) - static_cast<Int32>(Previous);
}

Int32 FGameMenu::Slider(FWidgetDrawList& DrawList, float Y, const Core::FString& Text, Int32 Value, Int32 Minimum, Int32 Maximum, Int32 Step, const char* Suffix) {
    const Int32 Index{mControlCount++};
    const FWidgetRect Track{625.0f, Y, 260.0f, 38.0f};
    const FWidgetRect Hit{Scale(Track)};
    const bool Focused{mUsingFocus && mFocus == Index};
    const bool Hovered{!mUsingFocus && Hit.Contains(mPointer.x, mPointer.y)};
    if (Hovered && mClicked && mMouseDown) {
        mDrag = Index;
    }
    if ((Hovered && mClicked) || mDrag == Index) {
        const float Fraction{std::clamp((mPointer.x - Hit.mX) / Hit.mWidth, 0.0f, 1.0f)};
        Value = Minimum + Step * static_cast<Int32>(std::lround(Fraction * (Maximum - Minimum) / Step));
    } else if (Focused) {
        Value = std::clamp(Value + mDirection * Step, Minimum, Maximum);
    }

    Label(DrawList, {255.0f, Y, 353.0f, 38.0f}, Text, 21.0f, Cream);
    Fill(DrawList, Track, Focused || Hovered ? Hover : Field, 4);
    const float Knob{Track.mX + 7.0f + (Track.mWidth - 14.0f) * (Value - Minimum) / (Maximum - Minimum)};
    Fill(DrawList, {Track.mX + 7.0f, Y + 16.0f, Track.mWidth - 14.0f, 6.0f}, Edge, 5);
    Fill(DrawList, {Track.mX + 7.0f, Y + 16.0f, Knob - Track.mX - 7.0f, 6.0f}, Gold, 5);
    Fill(DrawList, {Knob - 3.0f, Y + 10.0f, 6.0f, 18.0f}, Focused || Hovered ? BrightGold : Gold, 6);
    Label(DrawList, {892.0f, Y, 71.0f, 38.0f}, std::format("{}{}", Value, Suffix), 19.0f, Gold, true);
    return Value;
}

void FGameMenu::DrawCursor(FWidgetDrawList& DrawList) const {
    if (mUsingFocus) {
        return;
    }

    constexpr std::array<Int32, 14> Widths{2, 3, 4, 5, 6, 7, 8, 9, 10, 7, 5, 3, 3, 2};
    const float Unit{std::clamp(1.6f * mScale, 1.0f, 3.0f)};
    for (Int32 Row{}; Row < static_cast<Int32>(Widths.size()); ++Row) {
        const float Left{mPointer.x + (Row > 10 ? 3.0f * Unit : 0.0f)};
        const float Top{mPointer.y + Row * Unit};
        DrawList.AddSolidRect({Left - 1.0f, Top - 1.0f, Widths[Row] * Unit + 2.0f, Unit + 2.0f}, Ink, 12);
    }
    for (Int32 Row{}; Row < static_cast<Int32>(Widths.size()); ++Row) {
        const float Left{mPointer.x + (Row > 10 ? 3.0f * Unit : 0.0f)};
        DrawList.AddSolidRect({Left, mPointer.y + Row * Unit, Widths[Row] * Unit, Unit}, Cream, 13);
    }
}

void FGameMenu::Fill(FWidgetDrawList& DrawList, const FWidgetRect& Bounds, const FVector4& Color, Int32 Layer) const {
    DrawList.AddSolidRect(Scale(Bounds), Color, Layer);
}

void FGameMenu::Label(FWidgetDrawList& DrawList, const FWidgetRect& Bounds, const Core::FString& Text, float FontSize, const FVector4& Color, bool Center) const {
    DrawList.AddText(Scale(Bounds), Text, FontSize * mScale, Color, Center ? EWidgetHorizontalAlignment::Center : EWidgetHorizontalAlignment::Left, EWidgetVerticalAlignment::Center, 8);
}

FWidgetRect FGameMenu::Scale(const FWidgetRect& Bounds) const {
    return {mOrigin.x + Bounds.mX * mScale, mOrigin.y + Bounds.mY * mScale, Bounds.mWidth * mScale, Bounds.mHeight * mScale};
}
