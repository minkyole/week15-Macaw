/**
 * @file FGameApplication.h
 * @brief 내보낸 프로젝트의 시작 장면을 에디터 없이 실행하는 게임 애플리케이션입니다.
 * @ingroup Game
 */

#pragma once

#include "FClientSession.h"
#include "FGameChat.h"
#include "FGameMenu.h"
#include "RoomBrowser.h"
#include "Core/FEditorPlayChannel.h"
#include "Core/FrameTimer.h"
#include "Engine/Engine.h"
#include "Engine/FGameViewportClient.h"
#include "Engine/FProject.h"
#include "Engine/FSceneLoadJob.h"
#include "Engine/FSceneViewport.h"
#include "Network/NetTransport.h"
#include "Platform/Window.h"
#include "Renderer/Renderer.h"

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>

namespace Game {

    struct FLaunchOptions;

    /**
     * @brief 프로젝트를 열고 시작 장면을 Game 월드로 불러와 창, 입력, 렌더링 루프를 실행합니다.
     * @ingroup Game
     */
    /**
     * @brief 창을 띄우지 않고 지정한 카메라 위치들에서 화면을 PNG로 저장한 뒤 끝내는 오프스크린 캡처 설정입니다.
     * @details 뷰 파일은 한 줄에 "이름 X Y Z Pitch Yaw"(m, 도)이며, "이름 game"이면 게임 카메라 그대로 찍습니다.
     */
    struct FCaptureOptions {
        std::filesystem::path mDirectory{}; ///< 비어 있으면 캡처하지 않습니다.
        std::filesystem::path mViewsFile{};
        Uint32 mWarmupFrames{240}; ///< 첫 장 전에 기다릴 프레임 수(로딩·BeginPlay 안정화)입니다.
        Uint32 mFramesPerView{20};
    };

    class FGameApplication {
    private:
        struct FCaptureView {
            std::string mName{};
            bool mGameCamera{};
            FVector mLocation{};
            float mPitch{};
            float mYaw{};
        };

    public:
        /**
         * @brief Game 모듈의 리플렉션 타입을 등록합니다.
         */
        FGameApplication();

        /**
         * @brief 메시지 처리기, 뷰포트, 엔진, 렌더러와 창을 정리합니다.
         */
        ~FGameApplication();

    public:
        /**
         * @brief 프로젝트를 초기화하고 창이 닫히거나 월드가 정지할 때까지 프레임 루프를 실행합니다.
         * @param[in] Options 프로젝트 경로와 서버 접속 옵션입니다.
         * @return 정상 종료하면 0, 초기화나 프레임 처리에 실패하면 1입니다.
         */
        int Run(const Game::FLaunchOptions& Options);

        /**
         * @brief 다음 Run을 오프스크린 캡처 모드로 실행합니다.
         */
        void SetCaptureOptions(Game::FCaptureOptions Options);

        /**
         * @brief 장면을 에디터 월드로 열어 높이맵 지형(ALandscape)을 만들고 빌드한 뒤 다른 경로에 저장합니다.
         * @return 성공하면 0, 실패하면 1입니다.
         */
        int BakeLandscape(const std::filesystem::path& ProjectFile, const std::filesystem::path& SceneIn, const std::filesystem::path& SceneOut, const Core::FString& HeightmapPath, Int32 ComponentsX, Int32 ComponentsY, float X, float Y);
        int BakeStaticLighting(const std::filesystem::path& ProjectFile, const std::filesystem::path& ScenePath);

    private:
        bool LoadCaptureViews(Core::FString& Error);

        /**
         * @brief 캡처 모드에서 이번 프레임 카메라를 맞추고, 뷰가 끝나는 프레임이면 PNG를 저장합니다.
         * @return 모든 뷰를 찍었으면 true입니다.
         */
        bool UpdateCapture(bool BeforeDraw);

        /**
         * @brief 창이 포커스를 가진 동안 커서를 숨기고 창 중앙에 고정해 상대 이동만 게임에 전달합니다.
         * @details 게임 메뉴를 열거나 게임 컨트롤러가 커서를 표시하는 동안에는 고정을 풉니다.
         */
        void UpdateMouseCapture(bool LoadingScene);

        /**
         * @brief 프로젝트를 열고 창, 렌더러, 엔진을 초기화한 뒤 시작 장면으로 게임 월드를 시작합니다.
         * @param[in] Options 프로젝트 경로와 서버 접속 옵션입니다.
         * @param[out] Error 실패 원인을 받을 문자열입니다.
         * @return 시작 장면의 BeginPlay까지 성공하면 true, 실패하면 false입니다.
         * @note 단독 실행 장면에는 활성 카메라가 있어야 합니다.
         */
        bool Initialize(const Game::FLaunchOptions& Options, Core::FString& Error);
        bool StartStandalone(const Core::FString& Scene, Core::FString& Error);
        bool OpenNetworkConnection(std::string_view Endpoint, Core::FString& Error);
        bool LoadNetworkScene(std::string_view Offer, Core::FString& Error);
        bool PrepareNetworkScene(std::string_view Offer, Core::FString& Scene, Core::FString& LocalMap, Core::FString& Error);
        bool JoinNetworkScene(const Core::FString& Scene, const Core::FString& LocalMap, Core::FString& Error);
        // 인트로 시네마틱 씬을 띄우고, 서버가 보낸 게임 맵은 뒤에서 읽습니다. 시네마틱 씬이 없으면 false입니다.
        bool StartNetworkIntro(std::string_view Offer, const Core::FString& Ending, Core::FString& Error);
        // 시네마틱 씬이 세션 값으로 요청한 게임 맵을 프레임마다 조금씩 읽고, 끝나면 넘어갑니다.
        bool UpdatePreload(Core::FString& Error);
        void CancelPreload();
        bool IsCinematicLoading(Engine::UWorld& World);
        void ClearGameWorld();
        void LeaveRoom(Core::FString Reason);

        bool RunRoomBrowserFrame(Core::FTime DeltaTime, bool BlockInput, Core::FString& Error);
        void HandleRoomCommand(const Game::FRoomBrowser::FCommand& Command);
        void PollRoomBrowser();
        void ResetRoomConnection();
        void ReportRoomFailure(Core::FString Error, const char* Status = "");
        void ShowLoadingFrame(const Core::FString& Message);
        // 앱이 그리는 화면(메인화면, 로딩 화면)의 배경 음악입니다. 같은 곡이 이미 나오고 있으면 그대로 둡니다.
        void PlayAppMusic(const char* Path, float Volume);

        bool UpdateMenuInput(bool Minimized);
        bool CanUseChat() const;
        bool UpdateChatInput(bool Minimized);
        void OpenGameMenu(bool InGame);
        void CloseGameMenu();
        Game::FGameMenu::EAction DrawGameMenu(Core::FTime DeltaTime);
        void RunGameMenuAction(Game::FGameMenu::EAction Action);

        void RevertDisplayMode();
        void ApplyGameSettings(const Game::FGameSettings* Previous);
        void SaveGameSettings();
        void LimitFrameRate(std::chrono::steady_clock::time_point FrameStart) const;

        /**
         * @brief 게임 실행 실패를 로그에 기록합니다.
         * @param[in] Error 보고할 오류 메시지입니다.
         * @return 프로세스 종료 코드로 사용할 1입니다.
         */
        int ReportFailure(const Core::FString& Error) const;

        /**
         * @brief 메시지 처리기, 뷰포트, 엔진, 렌더러와 창을 역순으로 정리하며 여러 번 호출해도 안전합니다.
         */
        void Shutdown();

    private:
        Game::FCaptureOptions mCapture{};
        Core::TArray<FCaptureView> mCaptureViews{};
        Uint64 mCaptureFrame{};

        /**
         * @brief 게임 창과 Windows 메시지 처리 객체입니다.
         */
        Platform::FWindowsApplication mPlatform{};

        /**
         * @brief 애플리케이션이 소유한 렌더러입니다.
         */
        Renderer::FRenderer mRenderer{};

        /**
         * @brief 실행 중인 프로젝트입니다.
         */
        Engine::FProject mProject{};

        /**
         * @brief 게임 월드를 소유하고 갱신하는 엔진입니다.
         */
        Engine::UEngine mEngine{};

        /**
         * @brief 게임 월드의 입력과 장면 뷰를 처리하는 뷰포트 클라이언트입니다.
         */
        Engine::FGameViewportClient mGameClient{&mEngine};

        /**
         * @brief 게임 화면을 그릴 오프스크린 뷰포트이며, 초기화 전에는 비어 있습니다.
         */
        std::unique_ptr<Engine::FSceneViewport> mViewport{};

        /**
         * @brief 프레임 경과 시간 측정기입니다.
         */
        Core::FFrameTimer mTimer{};

        Game::FNetDriver mNetDriver{};
        std::unique_ptr<Game::FNetConnection> mServerConnection{};
        Game::FRoomBrowser mRoomBrowser{};
        Game::FGameChat mChat{};
        Game::FGameMenu mGameMenu{};
        Game::FGameSettings mGameSettings{};
        std::filesystem::path mSettingsPath{};
        std::chrono::steady_clock::time_point mSettingsSaveTime{};
        Engine::FWorldHandle mPausedWorld{};
        Game::FGameDisplayPreview mDisplayPreview{};
        float mSmoothedFrameSeconds{};
        Engine::FWidgetDrawList mMenuDrawList{};
        std::chrono::steady_clock::time_point mRoomDeadline{};
        Game::ENetMessage mRoomRequest{};
        Core::FString mConnectedEndpoint{};
        Core::FString mRoomReturnStatus{};
        bool mIsRoomConnection{};
        std::unique_ptr<Engine::FSceneLoadJob> mPreload{}; ///< 시네마틱 재생 중 뒤에서 읽는 게임 맵입니다.
        Core::FString mPreloadScene{};
        Core::FString mPreloadMap{}; ///< 멀티플레이: 서버에 Ready로 보낼 맵 설명입니다. 비어 있으면 싱글입니다.
        std::optional<std::chrono::steady_clock::time_point> mCinematicWaitStart{}; ///< 시네마틱 로딩 화면을 띄우기 시작한 시각입니다.
        const Engine::UWorld* mCheckedWorld{}; ///< 시네마틱 씬인지 마지막으로 확인한 월드입니다.
        bool mIsCinematicWorld{};
        const Engine::UWorld* mVisualReadyWorld{};
        unsigned mVisualStableFrames{};
        bool mVisualAssetsReady{};
        bool mLocalLoadingPending{};
        Game::FClientSession mClientSession{};
        Core::FEditorPlayChannel mEditorChannel{};
        Core::FEditorPlayChannel::FWorldSnapshot mServerWorld{};
    };

}
