#pragma once

#include "FGameTextInput.h"
#include "Core/Math/FVector2.h"
#include "CoreUObject/TObjectRef.h"
#include "Engine/UI/FWidgetDrawList.h"
#include "Network/NetProtocol.h"

#include <Windows.h>
#include <chrono>
#include <future>
#include <optional>
#include <string>
#include <string_view>

namespace Core {
    class FInput;
}

namespace Renderer {
    class FRenderer;
}

namespace Game {

    class FRoomBrowser {
    public:
        enum class EAction {
            None,
            Connect,
            Disconnect,
            SinglePlayer,
            Refresh,
            Create,
            Join,
            Settings,
            Quit
        };

        struct FCommand {
            Game::FRoomBrowser::EAction mAction{};
            Core::FString mPayload{};
        };

    public:
        void Initialize(Asset::UTexture2D* TitleBackground, Asset::UTexture2D* LoadingBackground, const Core::FString& Endpoint, bool HasTitle, Core::FString ServerDirectoryUrl);
        // 크레딧 화면에 보일 줄입니다. "# "로 시작하면 제목, 빈 줄은 간격입니다.
        void SetCredits(Core::TArray<Core::FString> Lines);
        void ShowTitle();
        void ShowServer();
        void ShowRooms(Core::FString Status = {});
        void Close();
        bool IsOpen() const;
        bool SetRooms(std::string_view Payload);
        void SetStatus(Core::FString Status, bool Busy = false);
        const Core::FString& GetRoomName() const;
        Core::FString GetNickname() const;

        bool HandleMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam);
        void CancelNicknameInput(HWND Window);

        Game::FRoomBrowser::FCommand Draw(Engine::FWidgetDrawList& DrawList, const FVector2& Size, const Core::FInput& Input, bool Interactive, HWND Window, const Renderer::FRenderer& TextRenderer);
        void SetLoadingRole(const Core::FString& Role);
        void SetLoadingGuides(Asset::UTexture2D* Hider, Asset::UTexture2D* Hunter);
        void DrawLoading(Engine::FWidgetDrawList& DrawList, const FVector2& Size, const Core::FString& Message, const Core::FInput& Input);
        void DrawLobby(Engine::FWidgetDrawList& DrawList, const FVector2& Size, std::optional<Uint8> LobbyState, const Core::FString& Notice);

    private:
        enum class EPage {
            None,
            Title,
            Nickname,
            Server,
            Rooms,
            Create,
            Credits
        };

    private:
        void UpdateServerAddress();
        void RequestServerConnection();

        void BeginNicknameInput(bool SinglePlayer);
        void HandleRoomCharacter(wchar_t Character);

        void SetLayout(const FVector2& Size);
        void DrawBackground(Engine::FWidgetDrawList& DrawList, Asset::UTexture2D* Background, float ShadeOpacity) const;
        void DrawTitle(Engine::FWidgetDrawList& DrawList);
        void DrawNickname(Engine::FWidgetDrawList& DrawList, HWND Window, const Renderer::FRenderer& TextRenderer, bool Focused);
        void DrawServer(Engine::FWidgetDrawList& DrawList);
        void DrawRooms(Engine::FWidgetDrawList& DrawList);
        void DrawCreate(Engine::FWidgetDrawList& DrawList);
        void DrawCredits(Engine::FWidgetDrawList& DrawList);
        void NavigateBack();
        void SubmitRoomName();
        void DrawPanel(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect) const;
        void DrawField(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect, const std::wstring& Value, const Core::FString& Placeholder) const;
        void DrawLabel(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect, const Core::FString& Value, float FontSize, const FVector4& Color, Engine::EWidgetHorizontalAlignment Alignment = Engine::EWidgetHorizontalAlignment::Left) const;
        bool Button(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect, const Core::FString& Label, bool Primary, bool Enabled = true) const;
        Engine::FWidgetRect ScaleRect(const Engine::FWidgetRect& Rect) const;

    private:
        CoreUObject::TObjectRef<Asset::UTexture2D> mTitleBackground{};
        CoreUObject::TObjectRef<Asset::UTexture2D> mLoadingBackground{};
        CoreUObject::TObjectRef<Asset::UTexture2D> mLoadingHider{}, mLoadingHunter{};
        Core::TArray<Game::FRoomInfo> mRooms{};
        Core::TArray<Core::FString> mCredits{};
        Core::FString mEndpoint{};
        Core::FString mServerDirectoryUrl{};
        std::future<Core::FString> mServerAddressRequest{};
        std::chrono::steady_clock::time_point mNextServerAddressRequest{};
        bool mConnectPending{};
        std::wstring mRoomInput{};
        Game::FGameTextInput mNickname{12, L"플레이어"};
        bool mNicknameSinglePlayer{};
        Core::FString mRoomName{};
        Core::FString mStatus{};
        Core::FString mLoadingRole{};
        Game::FRoomBrowser::FCommand mCommand{};
        Game::FRoomBrowser::EPage mPage{Game::FRoomBrowser::EPage::None};
        FVector2 mSize{};
        FVector2 mOffset{};
        FVector2 mMouse{};
        float mScale{1.0f};
        Uint32 mSelectedId{};
        bool mHasTitle{};
        bool mBusy{};
        bool mClicked{};
        bool mPressedEnter{};
        bool mReplaceInput{};
    };

}
