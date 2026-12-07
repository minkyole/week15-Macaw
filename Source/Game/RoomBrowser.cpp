#include "RoomBrowser.h"

#include "Asset/UTexture2D.h"
#include "Core/FilePath.h"
#include "Core/Input.h"
#include "Core/Log/Log.h"
#include "GameRuntime.h"
#include "Serialization/JsonArchive.h"

#include <Windows.h>
#include <winhttp.h>
#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <utility>

namespace Game {

    DEFINE_LOG_CATEGORY_STATIC(LogServerDirectory, Log, All);

    namespace {
        const FVector4 Ink{0.05f, 0.055f, 0.075f, 1.0f};
        const FVector4 Panel{0.08f, 0.085f, 0.11f, 0.96f};
        const FVector4 Line{0.33f, 0.29f, 0.26f, 1.0f};
        const FVector4 Cream{0.99f, 0.94f, 0.83f, 1.0f};
        const FVector4 Gold{0.95f, 0.73f, 0.40f, 1.0f};
        const FVector4 BrightGold{1.0f, 0.82f, 0.52f, 1.0f};
        const FVector4 Muted{0.76f, 0.73f, 0.71f, 1.0f};
        const FVector4 QuietButton{0.15f, 0.145f, 0.17f, 1.0f};
        const FVector4 FocusButton{0.24f, 0.21f, 0.21f, 1.0f};
        constexpr Engine::FWidgetRect NicknameField{365.0f, 322.0f, 550.0f, 51.0f};

        Core::FString DownloadServerAddress(const Core::FString& Url) {
            const std::wstring Address{Core::FilePath::FromUtf8(Url).wstring()};
            URL_COMPONENTS Parts{};
            Parts.dwStructSize = sizeof(Parts);
            Parts.dwHostNameLength = static_cast<DWORD>(-1);
            Parts.dwUserNameLength = static_cast<DWORD>(-1);
            Parts.dwPasswordLength = static_cast<DWORD>(-1);
            Parts.dwUrlPathLength = static_cast<DWORD>(-1);
            Parts.dwExtraInfoLength = static_cast<DWORD>(-1);
            if (!WinHttpCrackUrl(Address.c_str(), static_cast<DWORD>(Address.size()), 0, &Parts) || Parts.nScheme != INTERNET_SCHEME_HTTPS || Parts.dwHostNameLength == 0 || Parts.dwUrlPathLength == 0 || Parts.dwUserNameLength != 0 || Parts.dwPasswordLength != 0 || Parts.dwExtraInfoLength != 0) {
                return {};
            }

            using FHttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
            const FHttpHandle Session{WinHttpOpen(L"Macaw/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), &WinHttpCloseHandle};
            if (!Session || !WinHttpSetTimeouts(Session.get(), 2500, 2500, 2500, 2500)) {
                return {};
            }
            const std::wstring Host{Parts.lpszHostName, Parts.dwHostNameLength};
            const FHttpHandle Connection{WinHttpConnect(Session.get(), Host.c_str(), Parts.nPort, 0), &WinHttpCloseHandle};
            if (!Connection) {
                return {};
            }

            const auto Now{std::chrono::system_clock::now().time_since_epoch()};
            const auto Minute{std::chrono::duration_cast<std::chrono::minutes>(Now).count()};
            const std::wstring Path{std::format(L"{}?t={}", std::wstring_view{Parts.lpszUrlPath, Parts.dwUrlPathLength}, Minute)};
            const FHttpHandle Request{WinHttpOpenRequest(Connection.get(), L"GET", Path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE), &WinHttpCloseHandle};
            DWORD RedirectPolicy{WINHTTP_OPTION_REDIRECT_POLICY_NEVER};
            if (!Request || !WinHttpSetOption(Request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &RedirectPolicy, sizeof(RedirectPolicy)) || !WinHttpSendRequest(Request.get(), L"Cache-Control: no-cache\r\n", static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(Request.get(), nullptr)) {
                return {};
            }
            DWORD Status{};
            DWORD StatusSize{sizeof(Status)};
            if (!WinHttpQueryHeaders(Request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &Status, &StatusSize, WINHTTP_NO_HEADER_INDEX) || Status != HTTP_STATUS_OK) {
                return {};
            }

            Core::FString Body{};
            std::array<char, 1024> Buffer{};
            for (;;) {
                DWORD Bytes{};
                if (!WinHttpReadData(Request.get(), Buffer.data(), static_cast<DWORD>(Buffer.size()), &Bytes) || Body.size() + Bytes > 4096) {
                    return {};
                }
                if (Bytes == 0) {
                    break;
                }
                Body.append(Buffer.data(), Bytes);
            }

            Serialization::FJsonArchive Archive{Core::EArchiveMode::Loading};
            Core::FString Endpoint{};
            Uint64 ExpiresAtUnix{};
            if (!Archive.Parse(Body)) {
                return {};
            }
            Archive.Serialize("Endpoint", Endpoint);
            Archive.Serialize("ExpiresAtUnix", ExpiresAtUnix);
            const auto Seconds{std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count()};
            Core::FString EndpointHost{};
            std::uint16_t EndpointPort{};
            if (Archive.HasError() || ExpiresAtUnix <= static_cast<Uint64>(Seconds) || Endpoint.size() > 96 || Endpoint.find(':') == Core::FString::npos || !Game::ParseNetworkEndpoint(Endpoint, EndpointHost, EndpointPort) || EndpointHost.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.") != Core::FString::npos) {
                return {};
            }
            return Endpoint;
        }

        Core::FString FitLabel(std::string_view Text, std::size_t MaxCharacters) {
            std::size_t Position{};
            std::size_t Count{};
            for (; Position < Text.size(); ++Position) {
                if ((static_cast<unsigned char>(Text[Position]) & 0xc0) != 0x80 && ++Count > MaxCharacters) {
                    return Core::FString{Text.substr(0, Position)} + "...";
                }
            }
            return Core::FString{Text};
        }
    }

    void FRoomBrowser::Initialize(Asset::UTexture2D* TitleBackground, Asset::UTexture2D* LoadingBackground, const Core::FString& Endpoint, bool HasTitle, Core::FString ServerDirectoryUrl) {
        mTitleBackground = TitleBackground != nullptr ? TitleBackground : LoadingBackground;
        mLoadingBackground = LoadingBackground;
        mEndpoint = ServerDirectoryUrl.empty() ? Endpoint : Core::FString{};
        mHasTitle = HasTitle;
        mServerDirectoryUrl = std::move(ServerDirectoryUrl);
        UpdateServerAddress();
    }

    void FRoomBrowser::UpdateServerAddress() {
        if (mServerDirectoryUrl.empty()) {
            return;
        }

        const auto Now{std::chrono::steady_clock::now()};
        if (mServerAddressRequest.valid()) {
            if (mServerAddressRequest.wait_for(std::chrono::seconds{}) == std::future_status::ready) {
                Core::FString Address{mServerAddressRequest.get()};
                if (!Address.empty() && Address != mEndpoint) {
                    MACAW_LOG(LogServerDirectory, Log, "Discovered multiplayer server {}.", Address);
                }
                mEndpoint = std::move(Address);
                mNextServerAddressRequest = Now + std::chrono::seconds{15};
            }
            return;
        }
        if (Now >= mNextServerAddressRequest) {
            mServerAddressRequest = std::async(std::launch::async, DownloadServerAddress, mServerDirectoryUrl);
        }
    }

    void FRoomBrowser::RequestServerConnection() {
        if (!mServerDirectoryUrl.empty() && !mStatus.empty()) {
            mEndpoint.clear();
        }
        if (mEndpoint.empty()) {
            mNextServerAddressRequest = {};
        }
        mConnectPending = true;
        SetStatus({});
    }

    void FRoomBrowser::SetCredits(Core::TArray<Core::FString> Lines) {
        mCredits = std::move(Lines);
    }

    void FRoomBrowser::ShowTitle() {
        mPage = mHasTitle ? EPage::Title : EPage::Server;
        mConnectPending = false;
        SetStatus({});
    }

    void FRoomBrowser::ShowServer() {
        mPage = EPage::Server;
        mConnectPending = false;
        SetStatus({});
    }

    void FRoomBrowser::ShowRooms(Core::FString Status) {
        mPage = EPage::Rooms;
        SetStatus(std::move(Status));
    }

    void FRoomBrowser::Close() {
        mPage = EPage::None;
        SetStatus({});
    }

    bool FRoomBrowser::IsOpen() const {
        return mPage != EPage::None;
    }

    bool FRoomBrowser::SetRooms(std::string_view Payload) {
        if (!Game::DecodeRoomList(Payload, mRooms)) {
            return false;
        }
        if (std::ranges::find(mRooms, mSelectedId, &Game::FRoomInfo::mId) == mRooms.end()) {
            mSelectedId = mRooms.empty() ? 0 : mRooms.front().mId;
        }
        return true;
    }

    void FRoomBrowser::SetStatus(Core::FString Status, bool Busy) {
        mStatus = std::move(Status);
        mBusy = Busy;
    }

    const Core::FString& FRoomBrowser::GetRoomName() const {
        return mRoomName;
    }

    Core::FString FRoomBrowser::GetNickname() const {
        return mNickname.GetText();
    }

    bool FRoomBrowser::HandleMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam) {
        if (mPage == EPage::Nickname) {
            return mNickname.HandleMessage(Window, Message, WParam, LParam);
        }
        if (Message == WM_CHAR && mPage == EPage::Create && !mBusy) {
            HandleRoomCharacter(static_cast<wchar_t>(WParam));
            return true;
        }
        return false;
    }

    void FRoomBrowser::CancelNicknameInput(HWND Window) {
        mNickname.CancelComposition(Window);
    }

    void FRoomBrowser::BeginNicknameInput(bool SinglePlayer) {
        mNicknameSinglePlayer = SinglePlayer;
        mPage = EPage::Nickname;
        mNickname.SelectAll();
    }

    void FRoomBrowser::HandleRoomCharacter(wchar_t Character) {
        if (Character == 1) {
            mReplaceInput = true;
            return;
        }
        if (Character == 22) {
            if (OpenClipboard(nullptr)) {
                const auto Data{GetClipboardData(CF_UNICODETEXT)};
                const auto* Text{Data != nullptr ? static_cast<const wchar_t*>(GlobalLock(Data)) : nullptr};
                if (Text != nullptr) {
                    const std::size_t Length{std::min<std::size_t>(GlobalSize(Data) / sizeof(wchar_t), 96)};
                    for (std::size_t Index{}; Index < Length && Text[Index] >= L' ' && Text[Index] != 0x7f; ++Index) {
                        HandleRoomCharacter(Text[Index]);
                    }
                    GlobalUnlock(Data);
                }
                CloseClipboard();
            }
            return;
        }
        if (Character == L'\b') {
            if (mReplaceInput) {
                mRoomInput.clear();
                mReplaceInput = false;
            } else if (!mRoomInput.empty()) {
                mRoomInput.resize(Game::FGameTextInput::PreviousCharacter(mRoomInput, mRoomInput.size()));
            }
            return;
        }
        if (Character < L' ' || Character == 0x7f) {
            return;
        }
        if (mReplaceInput) {
            mRoomInput.clear();
            mReplaceInput = false;
        }
        if (mRoomInput.size() < 96) {
            mRoomInput.push_back(Character);
        }
    }

    FRoomBrowser::FCommand FRoomBrowser::Draw(Engine::FWidgetDrawList& DrawList, const FVector2& Size, const Core::FInput& Input, bool Interactive, HWND Window, const Renderer::FRenderer& TextRenderer) {
        if (mPage == EPage::Title || mPage == EPage::Nickname) {
            UpdateServerAddress();
        }
        SetLayout(Size);
        mMouse = Interactive ? Input.GetMousePosition() : FVector2{-1.0f, -1.0f};
        mClicked = Interactive && Input.WasPressed(Core::EKey::MouseLeft);
        const bool NicknameSubmit{mNickname.TakeSubmit()};
        const bool NicknameBack{mNickname.TakeCancel()};
        mPressedEnter = Interactive && (mPage == EPage::Nickname ? NicknameSubmit : Input.WasPressed(Core::EKey::Enter));
        mCommand = {};
        DrawBackground(DrawList, mTitleBackground.Get(), mPage == EPage::Title ? 0.20f : 0.51f);

        if (Interactive && (mPage == EPage::Nickname ? NicknameBack : Input.WasPressed(Core::EKey::Escape))) {
            NavigateBack();
            return std::move(mCommand);
        }

        switch (mPage) {
        case EPage::Title:
            DrawTitle(DrawList);
            break;
        case EPage::Nickname:
            DrawNickname(DrawList, Window, TextRenderer, Interactive && Input.IsFocused());
            break;
        case EPage::Server:
            DrawServer(DrawList);
            break;
        case EPage::Rooms:
            DrawRooms(DrawList);
            break;
        case EPage::Create:
            DrawCreate(DrawList);
            break;
        case EPage::Credits:
            DrawCredits(DrawList);
            break;
        case EPage::None:
            break;
        }
        return std::move(mCommand);
    }

    void FRoomBrowser::SetLoadingRole(const Core::FString& Role) {
        mLoadingRole = Role;
    }

    void FRoomBrowser::SetLoadingGuides(Asset::UTexture2D* Hider, Asset::UTexture2D* Hunter) {
        mLoadingHider = Hider;
        mLoadingHunter = Hunter;
    }

    void FRoomBrowser::DrawLoading(Engine::FWidgetDrawList& DrawList, const FVector2& Size, const Core::FString& Message, const Core::FInput& Input) {
        SetLayout(Size);
        DrawBackground(DrawList, mLoadingBackground.Get(), 0.18f);
        const bool Assigned{mLoadingRole == "Hider" || mLoadingRole == "Hunter"};
        const bool Hider{mLoadingRole == "Hider"};
        const unsigned Cell{static_cast<unsigned>((GetTickCount64() / 6000) % 6)};
        auto* Texture{Assigned ? (Hider ? mLoadingHider.Get() : mLoadingHunter.Get()) : nullptr};
        if (Texture != nullptr) {
            struct FTip { const char* Key; const char* Title; const char* Detail; };
            static const FTip HiderTips[]{
                {"우클릭", "타깃 설정", "상대 등에 표시하면 10초 뒤 근처 NPC가 공격합니다."},
                {"좌클릭", "발차기", "가까운 상대를 넘어뜨립니다."},
                {"Q", "변장", "외형을 바꿔 NPC 군중에 섞이세요."},
                {"E", "시설 이용", "시설 근처에서 NPC와 같은 행동을 합니다."},
                {"R 유지", "감정 표현", "동작을 선택하고 버튼을 놓으면 실행합니다."},
                {"T", "도발", "코치의 시선을 끄는 행동입니다."}};
            static const FTip HunterTips[]{
                {"우클릭 유지", "조준", "누르고 있는 동안 총을 꺼내 조준합니다."},
                {"좌클릭", "사격", "조준 중 발사해서 숨은 교육생을 잡으세요."},
                {"T", "거리 힌트", "10초 동안 거리 안내 / 쿨타임 30초"},
                {"팀 포획", "전원 탄약 +2", "누군가 교육생을 잡으면 코치 모두 2발 회복합니다."},
                {"주의", "NPC 오사격", "일반 NPC를 쏘면 탄약만 소모합니다."},
                {"주의", "탄약 소진", "코치 전원의 탄약이 0이면 교육생이 승리합니다."}};
            const auto& T{Hider ? HiderTips[Cell] : HunterTips[Cell]};
            Core::FString Key{T.Key};
            for (Index_t Slot{}; Slot < Core::FInput::MaxGamepads; ++Slot) {
                if (!Input.IsGamepadConnected(Slot)) continue;
                const auto Type{Input.GetGamepadState(Slot).Type};
                const bool PS{Type == Core::EGamepadType::PlayStation}, N{Type == Core::EGamepadType::Nintendo};
                if (Cell == 0) Key = PS ? "L2" : N ? "ZL" : "LT";
                else if (Cell == 1) Key = PS ? "R2" : N ? "ZR" : "RT";
                else if (Cell == 2) Key = Hider ? (PS ? "네모" : N ? "Y" : "X") : (PS ? "세모" : N ? "X" : "Y");
                else if (Hider && Cell == 3) Key = PS ? "O" : N ? "A" : "B";
                else if (Hider && Cell == 4) Key = PS ? "L1 유지" : N ? "L 유지" : "LB 유지";
                else if (Hider && Cell == 5) Key = PS ? "세모" : N ? "X" : "Y";
                if (!Hider && Cell == 0) Key += " 유지";
                break;
            }
            DrawPanel(DrawList, {160, 78, 960, 552});
            DrawLabel(DrawList, {190, 96, 900, 44}, Hider ? "내 역할: 교육생 / 군중 속에서 살아남으세요" : "내 역할: 코치 / 숨어 있는 교육생을 찾으세요", 23, Gold);
            const float Col{static_cast<float>(Cell % 2)}, Row{static_cast<float>(Cell / 2)};
            DrawList.AddTexturedRect(ScaleRect({190, 157, 430, 301}), Texture,
                {Col / 2, Row / 3, (Col + 1) / 2, (Row + 0.70f) / 3}, {1,1,1,1}, 4);
            DrawLabel(DrawList, {650, 175, 430, 48}, Hider ? "교육생" : "코치", 30, Gold);
            DrawLabel(DrawList, {650, 236, 430, 50}, "[" + Key + "] " + T.Title, 28, Cream);
            DrawLabel(DrawList, {650, 310, 420, 120}, T.Detail, 22, Cream);
            DrawLabel(DrawList, {190, 480, 900, 38}, "게임 중 F1 / 패드 방향키 위로 내 역할 조작법 보기", 21, Muted);
            DrawLabel(DrawList, {190, 558, 900, 48}, Message, 24, Cream, Engine::EWidgetHorizontalAlignment::Center);
        } else {
            DrawPanel(DrawList, {289, 501, 702, 105});
            DrawLabel(DrawList, {315, 523, 650, 60}, Message, 26, Cream, Engine::EWidgetHorizontalAlignment::Center);
        }
    }

    void FRoomBrowser::DrawLobby(Engine::FWidgetDrawList& DrawList, const FVector2& Size, std::optional<Uint8> LobbyState, const Core::FString& Notice) {
        SetLayout(Size);
        DrawPanel(DrawList, {20.0f, 20.0f, 330.0f, 61.0f});
        DrawLabel(DrawList, {32.0f, 25.0f, 306.0f, 24.0f}, mRoomName.empty() ? "멀티플레이 로비" : FitLabel(mRoomName, 15), 17.0f, Gold);

        Core::FString Status{"플레이어 연결 중"};
        if (!Notice.empty()) {
            Status = Notice;
        } else if (LobbyState) {
            if (*LobbyState & Game::LobbyHostFlag) {
                Status = *LobbyState & Game::LobbyCanStartFlag ? "Enter / 출발대 E : 게임 시작" : "두 명 이상 입장하면 시작할 수 있습니다";
            } else {
                Status = "방장이 게임을 시작할 때까지 기다려 주세요";
            }
        }
        DrawLabel(DrawList, {32.0f, 50.0f, 306.0f, 23.0f}, Status, 12.0f, Cream);
    }

    void FRoomBrowser::SetLayout(const FVector2& Size) {
        mSize = Size;
        mScale = std::min(Size.x / 1280.0f, Size.y / 720.0f);
        mOffset = {(Size.x - 1280.0f * mScale) * 0.5f, (Size.y - 720.0f * mScale) * 0.5f};
    }

    void FRoomBrowser::DrawBackground(Engine::FWidgetDrawList& DrawList, Asset::UTexture2D* Background, float ShadeOpacity) const {
        const Engine::FWidgetRect Full{0.0f, 0.0f, mSize.x, mSize.y};
        DrawList.AddSolidRect(Full, Ink, 0);
        if (Background != nullptr) {
            const float ImageAspect{static_cast<float>(Background->GetSizeX()) / std::max(1.0f, static_cast<float>(Background->GetSizeY()))};
            const float Aspect{mSize.x / std::max(1.0f, mSize.y)};
            const float CropX{(1.0f - std::min(1.0f, Aspect / ImageAspect)) * 0.5f};
            const float CropY{(1.0f - std::min(1.0f, ImageAspect / Aspect)) * 0.5f};
            DrawList.AddTexturedRect(Full, Background, {CropX, CropY, 1.0f - CropX, 1.0f - CropY}, {1.0f, 1.0f, 1.0f, 1.0f}, 1);
        }
        DrawList.AddSolidRect(Full, {Ink.x, Ink.y, Ink.z, ShadeOpacity}, 2);
    }

    void FRoomBrowser::DrawTitle(Engine::FWidgetDrawList& DrawList) {
        DrawList.AddSolidRect(ScaleRect({58.0f, 82.0f, 565.0f, 558.0f}), {0.05f, 0.055f, 0.075f, 0.77f}, 3);
        DrawList.AddSolidRect(ScaleRect({58.0f, 82.0f, 4.0f, 558.0f}), Gold, 4);
        DrawLabel(DrawList, {107.0f, 139.0f, 477.0f, 84.0f}, "코치님,", 64.0f, Cream);
        DrawLabel(DrawList, {107.0f, 222.0f, 477.0f, 87.0f}, "잠깐만요!", 64.0f, Gold);
        if (Button(DrawList, {107.0f, 352.0f, 325.0f, 56.0f}, "멀티플레이", true) || mPressedEnter) {
            BeginNicknameInput(false);
        }
        if (Button(DrawList, {107.0f, 420.0f, 325.0f, 56.0f}, "혼자 플레이", false)) {
            BeginNicknameInput(true);
        }
        if (Button(DrawList, {107.0f, 488.0f, 155.0f, 48.0f}, "설정", false)) {
            mCommand.mAction = EAction::Settings;
        }
        if (Button(DrawList, {277.0f, 488.0f, 155.0f, 48.0f}, "크레딧", false)) {
            mPage = EPage::Credits;
            SetStatus({});
        }
        if (Button(DrawList, {107.0f, 548.0f, 325.0f, 48.0f}, "종료", false)) {
            mCommand.mAction = EAction::Quit;
        }
        DrawLabel(DrawList, {107.0f, 600.0f, 477.0f, 34.0f}, mStatus, 16.0f, Gold);
    }

    void FRoomBrowser::DrawNickname(Engine::FWidgetDrawList& DrawList, HWND Window, const Renderer::FRenderer& TextRenderer, bool Focused) {
        DrawPanel(DrawList, {328.0f, 204.0f, 624.0f, 302.0f});
        DrawLabel(DrawList, {365.0f, 220.0f, 550.0f, 58.0f}, "닉네임 등록", 40.0f, Cream);
        DrawLabel(DrawList, {365.0f, 285.0f, 550.0f, 31.0f}, "점수판과 결과창에 표시할 이름 (1~12자)", 18.0f, Muted);
        const Engine::FWidgetRect Field{ScaleRect(NicknameField)};
        const bool Clicked{Focused && mClicked && Field.Contains(mMouse.x, mMouse.y)};
        mNickname.Draw(DrawList, Field, mScale, "닉네임을 입력하세요", Window, TextRenderer, Focused, Clicked, mMouse.x);
        DrawLabel(DrawList, {365.0f, 378.0f, 550.0f, 34.0f}, mStatus, 16.0f, Gold);
        if (Button(DrawList, {365.0f, 430.0f, 150.0f, 47.0f}, "뒤로", false)) {
            CancelNicknameInput(Window);
            ShowTitle();
        } else if (Button(DrawList, {704.0f, 430.0f, 211.0f, 47.0f}, "확인", true) || mPressedEnter) {
            mNickname.CompleteComposition(Window);
            if (!Game::IsValidNickname(GetNickname())) {
                SetStatus("앞뒤 공백 없이 1~12자로 입력해 주세요.");
            } else if (mNicknameSinglePlayer) {
                mCommand.mAction = EAction::SinglePlayer;
            } else {
                ShowServer();
                RequestServerConnection();
            }
        }
    }

    void FRoomBrowser::DrawServer(Engine::FWidgetDrawList& DrawList) {
        if (mConnectPending) {
            UpdateServerAddress();
            if (!mServerAddressRequest.valid()) {
                mConnectPending = false;
                if (mEndpoint.empty()) {
                    SetStatus("접속 가능한 서버를 찾지 못했습니다.");
                } else {
                    mCommand = {EAction::Connect, mEndpoint};
                }
            }
        }

        const bool Connecting{mConnectPending || mCommand.mAction == EAction::Connect};
        DrawPanel(DrawList, {328.0f, 246.0f, 624.0f, 228.0f});
        DrawLabel(DrawList, {365.0f, 262.0f, 550.0f, 58.0f}, "멀티플레이", 40.0f, Cream);
        DrawLabel(DrawList, {365.0f, 326.0f, 550.0f, 34.0f}, Connecting ? "서버에 연결하는 중" : mStatus, 16.0f, Gold);
        if (Button(DrawList, {365.0f, 398.0f, 150.0f, 47.0f}, "뒤로", false)) {
            NavigateBack();
        } else if (!Connecting && !mBusy && (Button(DrawList, {704.0f, 398.0f, 211.0f, 47.0f}, mStatus.empty() ? "방 목록 보기" : "다시 시도", true) || mPressedEnter)) {
            RequestServerConnection();
        }
    }

    void FRoomBrowser::DrawRooms(Engine::FWidgetDrawList& DrawList) {
        DrawPanel(DrawList, {169.0f, 64.0f, 942.0f, 592.0f});
        DrawLabel(DrawList, {209.0f, 85.0f, 510.0f, 59.0f}, "방 선택", 42.0f, Cream);
        if (Button(DrawList, {902.0f, 108.0f, 168.0f, 42.0f}, "새로고침", false, !mBusy)) {
            mCommand.mAction = EAction::Refresh;
        }

        DrawLabel(DrawList, {225.0f, 195.0f, 578.0f, 28.0f}, "방 이름", 16.0f, Muted);
        DrawLabel(DrawList, {812.0f, 195.0f, 100.0f, 28.0f}, "인원", 16.0f, Muted, Engine::EWidgetHorizontalAlignment::Center);
        DrawLabel(DrawList, {928.0f, 195.0f, 132.0f, 28.0f}, "상태", 16.0f, Muted, Engine::EWidgetHorizontalAlignment::Center);

        float RowY{226.0f};
        for (const auto& Room : mRooms) {
            const Engine::FWidgetRect Rect{209.0f, RowY, 861.0f, 35.0f};
            const auto Hit{ScaleRect(Rect)};
            const bool Hovered{Hit.Contains(mMouse.x, mMouse.y)};
            if (!mBusy && mClicked && Hovered) {
                mSelectedId = Room.mId;
            }
            const bool Selected{mSelectedId == Room.mId};
            DrawList.AddSolidRect(Hit, Selected ? FocusButton : (Hovered ? QuietButton : Ink), 4);
            if (Selected) {
                DrawList.AddSolidRect(ScaleRect({209.0f, RowY, 3.0f, 35.0f}), Gold, 5);
            }
            DrawLabel(DrawList, {225.0f, RowY, 578.0f, 35.0f}, FitLabel(Room.mName, 29), 19.0f, Cream);
            DrawLabel(DrawList, {812.0f, RowY, 100.0f, 35.0f}, std::format("{}/{}", Room.mPlayerCount, Game::MaxNetworkPlayers), 18.0f, Muted, Engine::EWidgetHorizontalAlignment::Center);
            const Core::FString State{Room.mInMatch ? "게임 중" : (Room.mPlayerCount >= Game::MaxNetworkPlayers ? "만석" : "입장 가능")};
            DrawLabel(DrawList, {928.0f, RowY, 132.0f, 35.0f}, State, 16.0f, Room.mInMatch ? Muted : Gold, Engine::EWidgetHorizontalAlignment::Center);
            RowY += 38.0f;
        }

        if (mRooms.empty() && !mBusy) {
            DrawLabel(DrawList, {209.0f, 278.0f, 861.0f, 57.0f}, "열린 방이 없습니다. 새 방을 만들어 보세요.", 23.0f, Muted, Engine::EWidgetHorizontalAlignment::Center);
        }
        DrawLabel(DrawList, {209.0f, 536.0f, 861.0f, 34.0f}, mStatus, 17.0f, Gold);

        if (Button(DrawList, {209.0f, 583.0f, 133.0f, 46.0f}, "뒤로", false)) {
            NavigateBack();
        }
        if (Button(DrawList, {715.0f, 583.0f, 168.0f, 46.0f}, "방 만들기", false, !mBusy)) {
            mPage = EPage::Create;
            mRoomInput.clear();
            mReplaceInput = false;
            SetStatus({});
        }

        const auto Selected{std::ranges::find(mRooms, mSelectedId, &Game::FRoomInfo::mId)};
        const bool Joinable{!mBusy && Selected != mRooms.end() && !Selected->mInMatch && Selected->mPlayerCount < Game::MaxNetworkPlayers};
        if (Button(DrawList, {902.0f, 583.0f, 168.0f, 46.0f}, "입장", true, Joinable) || (Joinable && mPressedEnter)) {
            mRoomName = Selected->mName;
            mCommand = {EAction::Join, std::to_string(Selected->mId)};
        }
    }

    void FRoomBrowser::DrawCreate(Engine::FWidgetDrawList& DrawList) {
        DrawPanel(DrawList, {328.0f, 204.0f, 624.0f, 302.0f});
        DrawLabel(DrawList, {365.0f, 220.0f, 550.0f, 58.0f}, "방 만들기", 40.0f, Cream);
        DrawLabel(DrawList, {365.0f, 285.0f, 550.0f, 31.0f}, "방 이름", 18.0f, Muted);
        DrawField(DrawList, {365.0f, 322.0f, 550.0f, 51.0f}, mRoomInput, "방 이름을 입력하세요");
        DrawLabel(DrawList, {365.0f, 378.0f, 550.0f, 34.0f}, mStatus, 16.0f, Gold);
        if (Button(DrawList, {365.0f, 430.0f, 150.0f, 47.0f}, "취소", false)) {
            NavigateBack();
        }
        if (Button(DrawList, {704.0f, 430.0f, 211.0f, 47.0f}, "만들고 입장", true, !mBusy) || (!mBusy && mPressedEnter)) {
            SubmitRoomName();
        }
    }

    // 크레딧 줄을 왼쪽 열부터 채우고, 넘치면 오른쪽 열로 넘깁니다. 두 열을 넘는 줄은 그리지 않습니다.
    void FRoomBrowser::DrawCredits(Engine::FWidgetDrawList& DrawList) {
        DrawPanel(DrawList, {169.0f, 64.0f, 942.0f, 592.0f});
        DrawLabel(DrawList, {209.0f, 85.0f, 510.0f, 59.0f}, "크레딧", 42.0f, Cream);

        constexpr float Top{160.0f};
        constexpr float Bottom{565.0f};
        constexpr float ColumnWidth{410.0f};
        const float Columns[]{209.0f, 650.0f};
        std::size_t Column{};
        float Y{Top};
        for (const auto& Entry : mCredits) {
            const bool Heading{Entry.starts_with("# ")};
            const float Height{Entry.empty() ? 10.0f : (Heading ? 34.0f : 25.0f)};
            if (Heading && Y > Top && Y + Height + 25.0f > Bottom) {
                Y = Bottom;  // 제목만 열 끝에 홀로 남지 않도록 다음 열에서 시작합니다.
            }
            if (Y + Height > Bottom) {
                if (++Column >= std::size(Columns)) {
                    break;
                }
                Y = Top;
                if (Entry.empty()) {
                    continue;
                }
            }
            if (Heading) {
                DrawLabel(DrawList, {Columns[Column], Y, ColumnWidth, Height}, FitLabel(std::string_view{Entry}.substr(2), 30), 21.0f, Gold);
            } else if (!Entry.empty()) {
                DrawLabel(DrawList, {Columns[Column] + 12.0f, Y, ColumnWidth - 12.0f, Height}, FitLabel(Entry, 40), 16.0f, Cream);
            }
            Y += Height;
        }
        if (mCredits.empty()) {
            DrawLabel(DrawList, {209.0f, 300.0f, 861.0f, 57.0f}, "Content/Credits.txt를 찾지 못했습니다.", 21.0f, Muted, Engine::EWidgetHorizontalAlignment::Center);
        }

        DrawLabel(DrawList, {600.0f, 583.0f, 470.0f, 46.0f}, "플레이해 주셔서 감사합니다!", 20.0f, Gold, Engine::EWidgetHorizontalAlignment::Right);
        if (Button(DrawList, {209.0f, 583.0f, 133.0f, 46.0f}, "뒤로", false) || mPressedEnter) {
            NavigateBack();
        }
    }

    void FRoomBrowser::NavigateBack() {
        switch (mPage) {
        case EPage::Title:
            mCommand.mAction = EAction::Settings;
            break;
        case EPage::Nickname:
        case EPage::Credits:
            ShowTitle();
            break;
        case EPage::Server:
            if (mHasTitle) {
                ShowTitle();
                mCommand.mAction = EAction::Disconnect;
            } else {
                mCommand.mAction = EAction::Settings;
            }
            break;
        case EPage::Rooms:
            ShowTitle();
            mCommand.mAction = EAction::Disconnect;
            break;
        case EPage::Create:
            if (mBusy) {
                ShowTitle();
                mCommand.mAction = EAction::Disconnect;
            } else {
                ShowRooms();
            }
            break;
        case EPage::None:
            break;
        }
    }

    void FRoomBrowser::SubmitRoomName() {
        const auto Name{Game::FGameTextInput::ToUtf8(mRoomInput)};
        if (!Game::IsValidRoomName(Name)) {
            SetStatus("앞뒤 공백 없이 방 이름을 입력해 주세요.");
            return;
        }
        mRoomName = Name;
        mCommand = {EAction::Create, Name};
    }

    void FRoomBrowser::DrawPanel(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect) const {
        DrawList.AddSolidRect(ScaleRect(Rect), Panel, 3);
        DrawList.AddSolidRect(ScaleRect({Rect.mX, Rect.mY, Rect.mWidth, 2.0f}), Gold, 4);
    }

    void FRoomBrowser::DrawField(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect, const std::wstring& Value, const Core::FString& Placeholder) const {
        DrawList.AddSolidRect(ScaleRect(Rect), Ink, 4);
        DrawList.AddSolidRect(ScaleRect({Rect.mX, Rect.mY + Rect.mHeight - 2.0f, Rect.mWidth, 2.0f}), mBusy ? Line : Gold, 5);
        std::size_t Offset{Value.size() > 26 ? Value.size() - 26 : 0};
        if (Offset > 0 && IS_LOW_SURROGATE(Value[Offset])) {
            ++Offset;
        }
        const auto Text{Value.empty() ? Placeholder : Game::FGameTextInput::ToUtf8(Value.substr(Offset)) + (mBusy ? "" : " |")};
        DrawLabel(DrawList, {Rect.mX + 15.0f, Rect.mY, Rect.mWidth - 30.0f, Rect.mHeight}, Text, 20.0f, Value.empty() || mReplaceInput ? Muted : Cream);
    }

    void FRoomBrowser::DrawLabel(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect, const Core::FString& Value, float FontSize, const FVector4& Color, Engine::EWidgetHorizontalAlignment Alignment) const {
        DrawList.AddText(ScaleRect(Rect), Value, FontSize * mScale, Color, Alignment, Engine::EWidgetVerticalAlignment::Center, 6);
    }

    bool FRoomBrowser::Button(Engine::FWidgetDrawList& DrawList, const Engine::FWidgetRect& Rect, const Core::FString& Label, bool Primary, bool Enabled) const {
        const auto Hit{ScaleRect(Rect)};
        const bool Hovered{Enabled && Hit.Contains(mMouse.x, mMouse.y)};
        const auto Color{Enabled ? (Primary ? (Hovered ? BrightGold : Gold) : (Hovered ? FocusButton : QuietButton)) : Ink};
        DrawList.AddSolidRect(Hit, Color, 4);
        DrawLabel(DrawList, Rect, Label, 21.0f, Enabled ? (Primary ? Ink : Cream) : Muted, Engine::EWidgetHorizontalAlignment::Center);
        return Hovered && mClicked;
    }

    Engine::FWidgetRect FRoomBrowser::ScaleRect(const Engine::FWidgetRect& Rect) const {
        return {mOffset.x + Rect.mX * mScale, mOffset.y + Rect.mY * mScale, Rect.mWidth * mScale, Rect.mHeight * mScale};
    }

}
