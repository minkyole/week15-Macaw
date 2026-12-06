#pragma once

#include "Core/Input.h"
#include "Engine/UI/FWidgetDrawList.h"

#include <Windows.h>
#include <chrono>
#include <filesystem>

namespace Engine {
    class FGameViewportClient;
}

namespace RenderCore {
    struct FShadowSettings;
}

namespace Game {

    struct FGameDisplayMode {
        Int32 mBorderless{};
        Int32 mResolution{1};

        bool operator==(const Game::FGameDisplayMode& Other) const;
    };

    struct FGameSettings {
        Game::FGameDisplayMode mDisplay{};
        Int32 mVSync{1};
        Int32 mFrameLimit{};
        Int32 mBrightness{100};
        Int32 mShowFps{};
        Int32 mRenderScale{100};
        Int32 mTextureFilter{};
        Int32 mFXAA{1};
        Int32 mDepthOfField{1};
        Int32 mFog{1};
        Int32 mMeshLod{1};
        Int32 mOcclusionCulling{1};
        Int32 mDepthPrepass{1};
        Int32 mSkinCache{};
        Int32 mShadows{1};
        Int32 mShadowFilter{1};
        Int32 mPcfKernel{};
        Int32 mPcssRadius{32};
        Int32 mCascades{};
        Int32 mShadowCache{1};
        Int32 mFarShadowUpdates{1};
        Int32 mShadowLightCulling{1};
        Int32 mMasterVolume{100};
        Int32 mMusicVolume{100};
        Int32 mEffectsVolume{100};
        Int32 mMute{};
        Int32 mMouseSensitivity{100};
        Int32 mInvertMouseY{};

        void Load(const std::filesystem::path& Path);
        bool Save(const std::filesystem::path& Path, Core::FString& Error) const;
        bool operator==(const Game::FGameSettings& Other) const;

        void ApplyToViewport(Engine::FGameViewportClient& Viewport) const;
        void ApplyToInput(Core::FInput& Input) const;
        void ApplyAudio() const;
        RenderCore::FShadowSettings GetShadows(RenderCore::FShadowSettings Shadows) const;
    };

    struct FGameResolution {
        Uint32 mWidth{};
        Uint32 mHeight{};
    };

    Game::FGameResolution GetGameResolution(Int32 Index);
    Int32 FindGameResolutionIndex(const FVector2& Size);
    Int32 GetGameFrameLimit(Int32 Index);

    class FGameDisplayPreview {
    public:
        static bool Apply(HWND Window, const Game::FGameResolution& Resolution, bool Borderless);

        bool Begin(HWND Window, const Game::FGameDisplayMode& Mode, Core::FString& Error);
        void Keep();
        void Revert(HWND Window);

        bool IsActive() const;
        bool IsExpired() const;
        Int32 GetRemainingSeconds() const;

    private:
        WINDOWPLACEMENT mPlacement{};
        LONG_PTR mStyle{};
        std::chrono::steady_clock::time_point mDeadline{};
    };

    class FGameMenu {
    public:
        enum class EAction {
            None,
            Close,
            ReturnToTitle,
            Quit,
            PreviewDisplay,
            KeepDisplay,
            RevertDisplay
        };

        enum class EPage {
            Home,
            Display,
            Graphics,
            Shadows,
            Audio,
            Controls
        };

        enum class ESurface {
            GameWindow,
            EditorViewport,
            EditorWindow
        };

    public:
        void Open(bool InGame, const Game::FGameDisplayMode& Display, Game::FGameMenu::ESurface Surface = Game::FGameMenu::ESurface::GameWindow);
        void Close();
        bool IsOpen() const;
        bool Back();

        const Game::FGameDisplayMode& GetDisplayDraft() const;
        void ResetDisplayDraft(const Game::FGameDisplayMode& Display);
        void SetStatus(Core::FString Status);

        Game::FGameMenu::EAction Draw(Engine::FWidgetDrawList& DrawList, const FVector2& Size, const FVector2& Mouse, const Core::FInput& Input, float DeltaTime, Game::FGameSettings& Settings, bool Online, bool CanReturnToTitle, Int32 PreviewSeconds, HWND Window);

    private:
        void UpdateInput(const Core::FInput& Input, const FVector2& Size, const FVector2& Mouse, float DeltaTime);
        void DrawSettings(Engine::FWidgetDrawList& DrawList, Game::FGameSettings& Settings, const FVector2& Size, HWND Window);
        Game::FGameMenu::EAction DrawConfirmation(Engine::FWidgetDrawList& DrawList, Int32 PreviewSeconds);
        void DrawCursor(Engine::FWidgetDrawList& DrawList) const;

        bool Button(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Bounds, const Core::FString& Label, bool Accent = false);
        Int32 Selector(Engine::FWidgetDrawList& DrawList, float Y, const Core::FString& Label, const Core::FString& Value);
        Int32 Slider(Engine::FWidgetDrawList& DrawList, float Y, const Core::FString& Label, Int32 Value, Int32 Minimum, Int32 Maximum, Int32 Step, const char* Suffix);

        void Fill(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Bounds, const FVector4& Color, Int32 Layer) const;
        void Label(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Bounds, const Core::FString& Text, float FontSize, const FVector4& Color, bool Center = false) const;
        Engine::FWidgetRect Scale(const Engine::FWidgetRect& Bounds) const;

    private:
        Game::FGameDisplayMode mDisplayDraft{};
        Game::FGameMenu::EPage mPage{};
        Game::FGameMenu::ESurface mSurface{};
        Game::FGameMenu::EAction mConfirmation{};
        Game::FGameMenu::EAction mAction{};
        Core::FString mStatus{};
        FVector2 mOrigin{};
        FVector2 mPointer{};
        FVector2 mLastMouse{};
        float mScale{1.0f};
        Int32 mControlCount{};
        Int32 mFocus{};
        Int32 mDrag{-1};
        Int32 mDirection{};
        bool mOpen{};
        bool mInGame{};
        bool mPointerReady{};
        bool mUsingFocus{};
        bool mClicked{};
        bool mMouseDown{};
        bool mActivate{};
    };

}
