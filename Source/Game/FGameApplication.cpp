/**
 * @file FGameApplication.cpp
 * @brief 내보낸 프로젝트의 시작 장면을 에디터 없이 실행하는 게임 애플리케이션입니다.
 * @ingroup Game
 */

#include "FGameApplication.h"
#include "Engine/FStaticLightmap.h"
#include "GameRuntime.h"
#include "RoomBrowser.h"
#include "Asset/Animation/UAnimGraph.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "Core/Guid.h"
#include "Core/Log/Log.h"
#include "Core/Stats.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/AActor.h"
#include "Engine/APawn.h"
#include "Engine/Audio/FAudioSystem.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/APlayerController.h"
#include "Engine/Audio/FAudioSystem.h"
#include "Engine/Component/UCameraComponent.h"
#include "Engine/Component/UMeshComponent.h"
#include "Engine/ULevel.h"
#include "Engine/FWorldContext.h"
#include "Engine/Landscape/ALandscape.h"
#include "Engine/SceneSerializer.h"
#include "Engine/UWorld.h"
#include "Engine/UGameInstance.h"
#include "Network/NetProtocol.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <format>
#include <initializer_list>
#include <sstream>
#include <thread>
#include <utility>

namespace Game {

    DEFINE_LOG_CATEGORY_STATIC(LogGame, Log, All);

    namespace {
        bool HasPendingVisualAssets(const Engine::UWorld& World) {
            bool Pending{};
            for (const auto* Level : World.GetActiveLevels()) {
                if (Level == nullptr) continue;
                for (const auto& Actor : Level->GetActors()) {
                    if (Actor->IsPendingDestroy()) continue;
                    for (const auto& Component : Actor->GetComponents()) {
                        const auto* Mesh{CoreUObject::Cast<Engine::UMeshComponent>(Component.get())};
                        if (Mesh == nullptr) continue;
                        Pending |= Mesh->HasPendingRenderAssets();
                    }
                }
            }
            return Pending;
        }

        bool IsNearLobbyStart(const Engine::UWorld& World) {
            const auto* Controller{World.GetFirstPlayerController()};
            const auto* Pawn{Controller != nullptr ? Controller->GetPawn() : nullptr};
            const auto* Station{World.FindActor("Lobby_Start")};
            if (Pawn == nullptr || Station == nullptr) {
                return false;
            }
            const FVector Offset{Pawn->GetActorLocation() - Station->GetActorLocation()};
            return std::abs(Offset.z) < 2.0f && Offset.x * Offset.x + Offset.y * Offset.y <= 2.4f * 2.4f;
        }

        void LoadAnimationGraphAssets(Asset::FAssetManager& Assets, const Asset::UAnimGraph& Graph) {
            Core::FString Error{};
            for (const auto& Node : Graph.GetNodes()) {
                if (Node.mType == "SequencePlayer") {
                    if (const auto* Path{Node.FindParameter("Sequence")}; Path != nullptr && !Path->empty()) {
                        Assets.LoadAnimSequence(Core::FilePath::FromUtf8(*Path), Error);
                    }
                } else if (Node.mType == "BlendSpacePlayer") {
                    if (const auto* Path{Node.FindParameter("BlendSpace")}; Path != nullptr && !Path->empty()) {
                        Assets.LoadBlendSpace(Core::FilePath::FromUtf8(*Path), Error);
                    }
                } else if (const auto* Machine{Graph.FindStateMachine(Node.mId)}) {
                    for (const auto& State : Machine->GetStates()) {
                        if (State.mGraph != nullptr) {
                            LoadAnimationGraphAssets(Assets, *State.mGraph);
                        }
                    }
                }
            }
        }

        // 시네마틱 씬과 앱이 주고받는 세션 값입니다. 시네마틱 스크립트(CinematicDirector.lua)가 같은 이름을 씁니다.
        constexpr const char* IntroScene{"Maps/Cinematic.masset"};
        constexpr const char* PreloadSceneKey{"Macaw.Preload.Scene"};       // 스크립트 → 앱: 뒤에서 읽을 게임 맵
        constexpr const char* PreloadProgressKey{"Macaw.Preload.Progress"}; // 앱 → 스크립트: 0~1
        constexpr const char* PreloadReadyKey{"Macaw.Preload.Ready"};       // 앱 → 스크립트: "1"이면 다 읽음
        constexpr const char* PreloadErrorKey{"Macaw.Preload.Error"};       // 앱 → 스크립트: 읽기 실패 사유
        constexpr const char* PreloadCommitKey{"Macaw.Preload.Commit"};     // 스크립트 → 앱: "1"이면 게임 맵으로 넘어감
        constexpr const char* PreloadNetworkKey{"Macaw.Preload.Network"};   // 앱 → 스크립트: 멀티플레이 입장 대기 중이면 "1"
        constexpr const char* CinematicReadyKey{"Macaw.Cinematic.Ready"};  // 스크립트 → 앱: "1"이면 에셋을 다 읽어 로딩 화면을 걷음
        constexpr const char* LoadingMusic{"Audio/Music/MUS_Loading_01.mp3"};   // 로딩 화면 배경 음악(시네마틱도 이어서 작게 틉니다)
        constexpr float LoadingMusicVolume{0.25f};
        constexpr const char* EndingKey{"Macaw.Ending"};                    // 스크립트 → 앱: 마지막 라운드 승리 팀("Hunter"/"Hider")이면 엔딩을 재생
        constexpr float PreloadBudgetMilliseconds{6.0f};
        constexpr std::string_view NetworkMapMismatch{"Client map does not match the server map."};
        constexpr const char* NetworkMapMismatchStatus{"서버와 게임 맵 버전이 다릅니다. 최신 클라이언트로 다시 접속해 주세요."};

        bool ShouldShowRuntimeDiagnostics(const Game::FLaunchOptions& Options) {
            if (Options.mEditorSession.IsValid()) {
                return true;
            }

#if defined(NDEBUG)
            return false;
#else
            Core::TStaticArray<wchar_t, 32768> Executable{};
            const DWORD Length{GetModuleFileNameW(nullptr, Executable.data(), static_cast<DWORD>(Executable.size()))};
            if (Length == 0 || Length >= Executable.size()) {
                return false;
            }

            const auto PackagedProject{std::filesystem::path{Executable.data()}.parent_path() / "Game.mproject"};
            std::error_code Error{};
            return Options.mProjectFile != PackagedProject && !std::filesystem::is_regular_file(PackagedProject, Error);
#endif
        }

        void ClearPreloadValues(Engine::UGameInstance& Instance) {
            for (const char* Key : {PreloadSceneKey, PreloadProgressKey, PreloadReadyKey, PreloadErrorKey, PreloadCommitKey, PreloadNetworkKey, CinematicReadyKey}) {
                Instance.RemoveSessionValue(Key);
            }
        }

        bool WaitForServerMessage(Game::FNetConnection& Connection, std::initializer_list<Game::ENetMessage> Expected, Game::FNetMessage& Message, Core::FString& Error) {
            const auto Deadline{std::chrono::steady_clock::now() + std::chrono::seconds{10}};
            while (std::chrono::steady_clock::now() < Deadline) {
                if (!Connection.Poll()) {
                    Error = "The server closed the connection during login.";
                    return false;
                }
                if (Connection.Read(Message)) {
                    if (std::ranges::find(Expected, Message.mType) != Expected.end()) {
                        return true;
                    }
                    Error = Message.mType == Game::ENetMessage::Rejected ? Message.mPayload : "Unexpected server login message.";
                    return false;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
            }

            Error = "The server did not respond during login.";
            return false;
        }

    }

    /**
     * @brief Game 모듈의 리플렉션 타입을 등록합니다.
     */
    Game::FGameApplication::FGameApplication() {
        Game::RegisterRuntimeTypes();
    }

    /**
     * @brief 메시지 처리기, 뷰포트, 엔진, 렌더러와 창을 정리합니다.
     */
    Game::FGameApplication::~FGameApplication() {
        Shutdown();
    }

    /**
     * @brief 프로젝트를 초기화하고 창이 닫히거나 월드가 정지할 때까지 프레임 루프를 실행합니다.
     */
    int Game::FGameApplication::Run(const Game::FLaunchOptions& Options) {
        mProject.SetShowRuntimeDiagnostics(ShouldShowRuntimeDiagnostics(Options));
        Core::FString Error{};

        MACAW_LOG(LogGame, Log, "Opening game project '{}'.", Core::FilePath::ToGenericUtf8(Options.mProjectFile));

        if (!Initialize(Options, Error)) {
            MACAW_LOG(LogGame, Error, "Cannot initialize game project '{}'. {}", Core::FilePath::ToGenericUtf8(Options.mProjectFile), Error);

            return ReportFailure(Error);
        }

        mTimer.Tick();

        while (mPlatform.PumpMessages() && !mEditorChannel.IsStopRequested()) {
            const auto FrameStart{std::chrono::steady_clock::now()};
            const Core::FTime DeltaTime{mTimer.Tick()};
            const bool Minimized{mPlatform.IsMinimized()};
            Core::FInput& Input{mPlatform.GetInput()};
            const bool BlockInput{UpdateChatInput(Minimized) || UpdateMenuInput(Minimized)};
            Input.SetGameInputEnabled(!Minimized && !BlockInput && !mRoomBrowser.IsOpen());
            if (mSettingsSaveTime != std::chrono::steady_clock::time_point{} && FrameStart >= mSettingsSaveTime) {
                SaveGameSettings();
            }
            if (mRoomBrowser.IsOpen()) {
                if (Minimized) {
                    mPlatform.WaitForMessages(16);
                } else if (!RunRoomBrowserFrame(DeltaTime, BlockInput, Error)) {
                    return ReportFailure(Error);
                } else {
                    LimitFrameRate(FrameStart);
                }
                continue;
            }
            if (mServerConnection != nullptr && !mPreloadMap.empty()) {
                // 인트로를 보는 동안에는 아직 서버 월드에 들어가지 않았으므로 연결만 살펴봅니다.
                if (!mServerConnection->Poll()) {
                    this->LeaveRoom("서버 연결이 끊겼습니다.");
                    continue;
                }
            } else if (mServerConnection != nullptr) {
                auto* World{mEngine.GetWorld()};
                Core::FString TravelOffer{};
                if (World == nullptr || !mClientSession.Tick(*World, *mServerConnection, Input, DeltaTime.GetBase(), TravelOffer, Error)) {
                    MACAW_LOG(LogGame, Warning, "{}", World != nullptr ? Error : "The client lost its game world.");
                    if (!mIsRoomConnection) {
                        break;
                    }

                    LeaveRoom(Error);
                    continue;
                }
                if (!TravelOffer.empty()) {
                    // 마지막 라운드가 끝났으면 PlayerController가 남긴 승리 팀으로 엔딩을 재생합니다(월드를 비우기 전에 읽음).
                    Core::FString Ending{};
                    if (auto* Instance{World->GetGameInstance()}; Instance != nullptr && Instance->TryGetSessionValue(EndingKey, Ending)) {
                        Instance->RemoveSessionValue(EndingKey);
                    }
                    ShowLoadingFrame("다음 장면을 불러오는 중");
                    CancelPreload();
                    ClearGameWorld();
                    Error.clear();
                    bool Entered{StartNetworkIntro(TravelOffer, Ending, Error)};
                    if (!Entered && Error.empty()) {
                        Entered = LoadNetworkScene(TravelOffer, Error);
                    }
                    if (!Entered) {
                        this->LeaveRoom(Error);
                    }
                    mTimer.Tick();
                    continue;
                }
                const auto LobbyState{mClientSession.GetLobbyState()};
                constexpr Uint8 StartFlags{Game::LobbyHostFlag | Game::LobbyCanStartFlag};
                if (!Minimized && !mClientSession.IsTravelPending() && LobbyState && (*LobbyState & StartFlags) == StartFlags) {
                    bool Interact{Input.WasPressed(Core::EKey::E, Core::EInputRoute::Game)};
                    for (Index_t Pad{}; Pad < Core::FInput::MaxGamepads; ++Pad) {
                        if (Input.IsGamepadConnected(Pad)) {
                            Interact |= Input.WasGamepadButtonPressed(Pad, Core::EGamepadButton::East, Core::EInputRoute::Game);
                            break;
                        }
                    }

                    if (Input.WasPressed(Core::EKey::Enter, Core::EInputRoute::Game) || (Interact && IsNearLobbyStart(*World))) {
                        mServerConnection->Queue(Game::ENetMessage::StartMatch);
                        mServerConnection->Flush();
                    }
                }
                if (mClientSession.IsTravelPending()) {
                    mChat.Close(mPlatform.GetWindowHandle());
                    ShowLoadingFrame("게임 시작을 준비하는 중");
                    continue;
                }
            }
            if (Minimized) {
                MsgWaitForMultipleObjects(0, nullptr, false, 16, QS_ALLINPUT);

                continue;
            }

            const Core::FScopedStatFrame StatFrame{};

            mRenderer.BeginFrame(mPlatform.GetWidth(), mPlatform.GetHeight());

            if (!mViewport->Resize(mPlatform.GetWidth(), mPlatform.GetHeight())) {
                return ReportFailure("Cannot resize the game viewport");
            }

			Engine::UWorld* InputWorld{mEngine.GetWorld()};

            if (!BlockInput && InputWorld != nullptr && InputWorld->GetPlayState() == Engine::EWorldPlayState::Playing) {
                mGameClient.ProcessInput(Input, DeltaTime.GetBase());
            }

            mEngine.Tick(DeltaTime, false);
            if (auto* LoadingWorld{mEngine.GetWorld()}) {
                if (auto* Instance{LoadingWorld->GetGameInstance()}) {
                    Core::FString Request{};
                    mLocalLoadingPending = Instance->TryGetSessionValue("Macaw.Loading.Request", Request) && Request == "1";
                    if (mLocalLoadingPending) ShowLoadingFrame("장면을 불러오는 중");
                }
            }

            Engine::FWorldHandle Replacement{};
            Core::FString TransitionError{};
            const bool SceneChanged{!mPausedWorld.IsValid() && mEngine.ProcessSceneTransition(mEngine.GetWorldHandle(), Replacement, TransitionError)};

            if (SceneChanged) {
                mLocalLoadingPending = false;
                if (auto* NewWorld{mEngine.GetWorld()}) {
                    if (auto* Instance{NewWorld->GetGameInstance()}) Instance->RemoveSessionValue("Macaw.Loading.Request");
                }
                mCheckedWorld = nullptr;
                mVisualReadyWorld = nullptr;
            }
            if (SceneChanged && !mGameClient.SetWorld(Replacement)) {
                return ReportFailure("Cannot connect the new game scene");
            }

            if (!TransitionError.empty()) {
                if (SceneChanged && mEngine.GetWorld() == nullptr) {
                    return ReportFailure(TransitionError);
                }

                Core::ErrorHandler::Report("Scene transition", TransitionError, Core::ErrorHandler::EErrorLevel::Warning);
            }

            if (Core::FString PreloadError{}; !UpdatePreload(PreloadError)) {
                if (mServerConnection == nullptr) {
                    return ReportFailure(PreloadError);
                }
                this->LeaveRoom(PreloadError);
                mTimer.Tick();
                continue;
            }

			const Engine::FWorldContext* ActiveContext{mEngine.GetWorldContext(mEngine.GetWorldHandle())};
			const bool LoadingScene{ActiveContext != nullptr && ActiveContext->IsLoadingScene()};
            if (LoadingScene) {
                PlayAppMusic(LoadingMusic, LoadingMusicVolume);
            }
            Engine::UWorld* World{ActiveContext != nullptr ? ActiveContext->GetWorld() : nullptr};

			// 비동기 로딩 중에는 월드가 비어 있어도 로딩 UI 출력을 계속 진행
			if (!LoadingScene) {
				if (World == nullptr || World->GetActiveCamera() == nullptr) {
					return ReportFailure("The game world has no active camera");
				}

				if (mServerConnection == nullptr && World->GetPlayState() == Engine::EWorldPlayState::Stopped) {
					break;
				}
			}

            // 시네마틱 씬은 연출 스크립트가 에셋을 다 읽었다고 알릴 때까지 로딩 화면을 보여 줍니다(첫 컷이 하얗게 보이지 않게).
            if (!LoadingScene && IsCinematicLoading(*World)) {
                ShowLoadingFrame("장면을 불러오는 중");
                continue;
            }

            if (!LoadingScene && mPreload != nullptr && World != nullptr && World->GetGameInstance() != nullptr) {
                Core::FString Commit{};
                if (World->GetGameInstance()->TryGetSessionValue(PreloadCommitKey, Commit) && Commit == "1") {
                    ShowLoadingFrame("게임 맵을 준비하는 중");
                    continue;
                }
            }
            if (mLocalLoadingPending) {
                ShowLoadingFrame("장면을 불러오는 중");
                continue;
            }
            if (!LoadingScene && !mIsCinematicWorld) {
                if (mVisualReadyWorld != World) {
                    mVisualReadyWorld = World;
                    mVisualAssetsReady = false;
                    mVisualStableFrames = 0;
                }
                if (!mVisualAssetsReady) {
                    mVisualStableFrames = HasPendingVisualAssets(*World) ? 0 : mVisualStableFrames + 1;
                    mVisualAssetsReady = mVisualStableFrames >= 3;
                    if (!mVisualAssetsReady) {
                        ShowLoadingFrame("메시와 텍스처를 준비하는 중");
                        continue;
                    }
                }
            }

            if (ActiveContext != nullptr && mEditorChannel.IsDebugDrawingEnabled()) {
                mEditorChannel.ReadWorld(mServerWorld);
                mGameClient.SetServerDebugSnapshot(ActiveContext->GetTransitionState().mCurrentScenePath == mServerWorld.mScene.data() ? &mServerWorld : nullptr);
            } else {
                mGameClient.SetServerDebugSnapshot(nullptr);
            }

            UpdateMouseCapture(LoadingScene);

            const bool Capturing{!mCapture.mDirectory.empty() && !LoadingScene};

            if (Capturing) {
                UpdateCapture(true);
            }

            mEngine.SynchronizeWorld();
            mViewport->Draw();
            mMenuDrawList.Clear();
            if (mIsRoomConnection && mPreloadMap.empty() && mClientSession.GetLobbyState()) {
                mRoomBrowser.DrawLobby(mMenuDrawList, mViewport->GetSize(), mClientSession.GetLobbyState(), mClientSession.GetRoomNotice());
            }
            if (CanUseChat()) {
                mChat.Draw(mMenuDrawList, mViewport->GetSize(), mPlatform.GetWindowHandle(), Input, mRenderer, mClientSession.GetChatHistory());
            }
            mRenderer.RenderViewportUI(mViewport->GetRenderTarget(), mMenuDrawList, mViewport->GetSize());
            const auto MenuAction{DrawGameMenu(DeltaTime)};

            if (Capturing && UpdateCapture(false)) {
                break;
            }

            if (!mRenderer.CopyToBackBuffer(mViewport->GetRenderTarget())) {
                return ReportFailure("Cannot display the game viewport");
            }

            mRenderer.Present();
            RunGameMenuAction(MenuAction);
            LimitFrameRate(FrameStart);
        }

        Shutdown();

        return 0;
    }

    int Game::FGameApplication::BakeStaticLighting(const std::filesystem::path& ProjectFile, const std::filesystem::path& ScenePath) {
        Core::FString Error{};
        if (!mProject.Open(ProjectFile, Error)) {
            MACAW_LOG(LogGame, Error, "Lightmap: {}", Error);
            return 1;
        }

        std::error_code FileError{};
        const auto SavedTime{std::filesystem::last_write_time(ScenePath, FileError)};
        if (FileError) {
            MACAW_LOG(LogGame, Error, "Lightmap: {}", FileError.message());
            return 1;
        }

        const auto Context{Engine::FSceneSerializer::Load(ScenePath, Error, mProject.GetAssets())};
        const auto Lightmap{Context != nullptr ? Engine::BakeStaticLightmap(*Context->GetWorld(), Error) : nullptr};
        if (Lightmap == nullptr) {
            MACAW_LOG(LogGame, Error, "Lightmap: {}", Error);
            return 1;
        }
        if (std::filesystem::last_write_time(ScenePath, FileError) != SavedTime || FileError) {
            MACAW_LOG(LogGame, Error, "Lightmap: the level changed on disk during the bake");
            return 1;
        }
        if (!Engine::FSceneSerializer::SaveStaticLightmap(ScenePath, *Lightmap, Error)) {
            MACAW_LOG(LogGame, Error, "Lightmap: {}", Error);
            return 1;
        }

        MACAW_LOG(LogGame, Log, "Saved a {} x {} static lightmap for {} components in {}.", Lightmap->mWidth, Lightmap->mHeight, Lightmap->mReceivers.size(), Core::FilePath::ToGenericUtf8(ScenePath));
        return 0;
    }

    int Game::FGameApplication::BakeLandscape(const std::filesystem::path& ProjectFile, const std::filesystem::path& SceneIn, const std::filesystem::path& SceneOut, const Core::FString& HeightmapPath, Int32 ComponentsX, Int32 ComponentsY, float X, float Y) {
        Core::FString Error{};

        if (!mProject.Open(ProjectFile, Error)) {
            MACAW_LOG(LogGame, Error, "Bake: {}", Error);
            return 1;
        }

        auto Context{Engine::FSceneSerializer::Load(SceneIn, Error, mProject.GetAssets(), Engine::EWorldType::Editor)};
        Engine::UWorld* World{Context != nullptr ? Context->GetWorld() : nullptr};

        if (World == nullptr) {
            MACAW_LOG(LogGame, Error, "Bake: could not load scene: {}", Error);
            return 1;
        }

        auto* Landscape{CoreUObject::Cast<Engine::ALandscape>(World->SpawnActor(Engine::ALandscape::StaticClass()))};

        if (Landscape == nullptr || !Landscape->SetComponentCountX(ComponentsX) || !Landscape->SetComponentCountY(ComponentsY) || !Landscape->SetProxySizeInComponents(2) || !Landscape->SetQuadsPerSection(63)) {
            MACAW_LOG(LogGame, Error, "Bake: could not create Landscape.");
            return 1;
        }

        Landscape->SetName("Landscape");
        Landscape->SetActorTransform(FTransform{FVector{X, Y, 0.0f}, FQuat{FRotator{0.0f, 0.0f, 0.0f}}, FVector{1.0f, 1.0f, 1.0f}});
        Landscape->SetHeightmapPath(HeightmapPath);

        if (!Landscape->BuildLandscape(Error)) {
            MACAW_LOG(LogGame, Error, "Bake: build failed: {}", Error);
            return 1;
        }

        if (!Engine::FSceneSerializer::Save(SceneOut, Context.get(), Error)) {
            MACAW_LOG(LogGame, Error, "Bake: save failed: {}", Error);
            return 1;
        }

        MACAW_LOG(LogGame, Log, "Bake: saved {}", Core::FilePath::ToGenericUtf8(SceneOut) + " with " + std::to_string(Landscape->GetStreamingProxies().size()) + " proxies.");
        return 0;
    }

    /**
     * @brief 프로젝트를 열고 창, 렌더러, 엔진을 초기화한 뒤 시작 장면으로 게임 월드를 시작합니다.
     */
    bool Game::FGameApplication::Initialize(const Game::FLaunchOptions& Options, Core::FString& Error) {
        if (Options.mEditorSession.IsValid() && !mEditorChannel.Open(Options.mEditorSession)) {
            Error = "Cannot open the editor multiplayer channel.";
            return false;
        }

        if (!mProject.Open(Options.mProjectFile, Error)) {
            return false;
        }

        const std::wstring Title{Core::FilePath::FromUtf8(mProject.GetName()).wstring()};

        if (!mCapture.mDirectory.empty() && !LoadCaptureViews(Error)) {
            return false;
        }

        if (!mPlatform.Create(Title.c_str(), 1280, 720, mCapture.mDirectory.empty())) {
            Error = "Cannot create the game window";

            return false;
        }

        if (mCapture.mDirectory.empty()) {
            mSettingsPath = mProject.GetRootPath() / "Saved/GameSettings.ini";
            mGameSettings.Load(mSettingsPath);
            const auto& Mode{mGameSettings.mDisplay};
            if (!Game::FGameDisplayPreview::Apply(mPlatform.GetWindowHandle(), Game::GetGameResolution(Mode.mResolution), Mode.mBorderless != 0)) {
                mGameSettings.mDisplay = {};
                MACAW_LOG(LogGame, Warning, "Cannot restore the saved display mode.");
            }
        }

        mRenderer.SetProjectPaths(*mProject.GetAssets(), mProject.GetRootPath() / "Saved/ShaderCache", mProject.UsesForwardShading());
        mEngine.SetProject(&mProject);

        if (!mRenderer.Initialize(mPlatform.GetWindowHandle(), mPlatform.GetWidth(), mPlatform.GetHeight()) || !mEngine.Initialize(&mRenderer)) {
            Error = "Cannot initialize the game renderer or engine";

            return false;
        }

        mViewport = std::make_unique<Engine::FSceneViewport>(&mRenderer, &mGameClient);
        ApplyGameSettings(nullptr);
        mPlatform.SetMessageHandler([this](HWND Window, UINT Message, WPARAM WParam, LPARAM LParam) {
            if (mGameMenu.IsOpen()) {
                if (Message == WM_SETCURSOR && LOWORD(LParam) == HTCLIENT && mPlatform.GetInput().IsFocused()) {
                    SetCursor(nullptr);
                    return true;
                }
            } else if (mRoomBrowser.IsOpen()) {
                return mRoomBrowser.HandleMessage(Window, Message, WParam, LParam);
            } else if (mChat.IsOpen()) {
                return mChat.HandleMessage(Window, Message, WParam, LParam);
            }
            return false;
        });

        const bool HasTitle{!mProject.GetMultiplayerLobbyScene().empty()};
        auto* Assets{mProject.GetAssets()};
        Core::FString BackgroundError{};
        auto* TitleBackground{HasTitle ? Assets->LoadTexture("UI/TitleBackground.png", BackgroundError) : nullptr};
        auto* LoadingBackground{Assets->LoadTexture("UI/WesternLoadingBackground.png", BackgroundError)};
        if (LoadingBackground == nullptr && HasTitle) {
            LoadingBackground = Assets->LoadTexture("UI/LoadingScreen.png", BackgroundError);
        }

        const Core::FString Endpoint{std::format("{}:{}", Options.mHost.empty() ? "127.0.0.1" : Options.mHost, Options.mPort)};
        const bool DiscoverServer{HasTitle && Options.mHost.empty() && !Options.mEditorSession.IsValid() && mCapture.mDirectory.empty()};
        mRoomBrowser.Initialize(TitleBackground, LoadingBackground, Endpoint, HasTitle, DiscoverServer ? mProject.GetMultiplayerServerDirectoryUrl() : Core::FString{});
        Core::FString GuideError{};
        mRoomBrowser.SetLoadingGuides(mProject.GetAssets()->LoadTexture("UI/RoleInstructionsHider.png", GuideError),
            mProject.GetAssets()->LoadTexture("UI/RoleInstructionsHunter.png", GuideError));
        // 제목 화면의 크레딧은 콘텐츠의 Credits.txt(UTF-8)에서 읽습니다. 팀원이 빌드 없이 고칠 수 있습니다.
        Core::FString CreditsError{};
        if (const auto CreditsPath{mProject.GetAssets()->ResolvePath(Core::FilePath::FromUtf8("Credits.txt"), CreditsError)}; !CreditsPath.empty()) {
            std::ifstream CreditsFile{CreditsPath, std::ios::binary};
            Core::TArray<Core::FString> Lines{};
            for (std::string Line; std::getline(CreditsFile, Line);) {
                if (!Line.empty() && Line.back() == '\r') {
                    Line.pop_back();
                }
                if (Lines.empty() && Line.starts_with("\xEF\xBB\xBF")) {
                    Line.erase(0, 3);
                }
                Lines.push_back(std::move(Line));
            }
            mRoomBrowser.SetCredits(std::move(Lines));
        }
        if (HasTitle && mCapture.mDirectory.empty() && (Options.mEditorRoomFlow || mEditorChannel.GetPort() == 0)) {
            mRoomBrowser.ShowTitle();
            return true;
        }
        if (Options.mHost.empty()) {
            return StartStandalone(mProject.GetStartupScene(), Error);
        }

        if (!OpenNetworkConnection(Endpoint, Error)) {
            return false;
        }
        Game::FNetMessage Offer{};
        if (!WaitForServerMessage(*mServerConnection, {Game::ENetMessage::Welcome, Game::ENetMessage::RoomList}, Offer, Error)) {
            return false;
        }
        if (Offer.mType == Game::ENetMessage::Welcome) {
            return LoadNetworkScene(Offer.mPayload, Error);
        }

        mRoomBrowser.ShowRooms();
        if (mRoomBrowser.SetRooms(Offer.mPayload)) {
            return true;
        }
        Error = "서버에서 잘못된 방 목록을 받았습니다.";
        return false;
    }

    void Game::FGameApplication::UpdateMouseCapture(bool LoadingScene) {
        const Core::FInput& Input{mPlatform.GetInput()};

        const Engine::UWorld* World{mEngine.GetWorld()};
        const Engine::APlayerController* Controller{World != nullptr ? World->GetFirstPlayerController() : nullptr};
        const bool ControllerShowsCursor{Controller != nullptr && Controller->ShouldShowMouseCursor()};

        // 포커스를 잃으면 CaptureMouse가 스스로 풀고, 창으로 돌아오면 다시 잡습니다.
        if (!mGameMenu.IsOpen() && !mChat.IsOpen() && !ControllerShowsCursor && Input.IsFocused() && mCapture.mDirectory.empty() && !LoadingScene && !mPlatform.IsMinimized()) {
            const RECT Bounds{0, 0, static_cast<LONG>(mPlatform.GetWidth()), static_cast<LONG>(mPlatform.GetHeight())};
            mPlatform.CaptureMouse(Bounds);
        } else {
            mPlatform.ReleaseMouseCapture();
        }
    }

    void Game::FGameApplication::SetCaptureOptions(Game::FCaptureOptions Options) {
        mCapture = std::move(Options);
    }

    /**
     * @brief 뷰 파일("이름 X Y Z Pitch Yaw" 또는 "이름 game")을 읽습니다. 파일이 없으면 게임 카메라 한 장입니다.
     */
    bool Game::FGameApplication::LoadCaptureViews(Core::FString& Error) {
        mCaptureViews.clear();
        std::error_code Code{};
        std::filesystem::create_directories(mCapture.mDirectory, Code);

        if (mCapture.mViewsFile.empty()) {
            mCaptureViews.push_back(FCaptureView{.mName = "game", .mGameCamera = true});

            return true;
        }

        std::ifstream File{mCapture.mViewsFile};

        if (!File) {
            Error = "Cannot open capture views file";

            return false;
        }

        std::string Line{};

        while (std::getline(File, Line)) {
            std::istringstream Stream{Line};
            FCaptureView View{};
            std::string Second{};

            if (!(Stream >> View.mName) || View.mName.starts_with('#')) {
                continue;
            }

            if (!(Stream >> Second) || Second == "game") {
                View.mGameCamera = true;
            } else {
                float X{std::stof(Second)}, Y{}, Z{};
                Stream >> Y >> Z >> View.mPitch >> View.mYaw;
                View.mLocation = FVector{X, Y, Z};
            }

            mCaptureViews.push_back(std::move(View));
        }

        if (mCaptureViews.empty()) {
            Error = "Capture views file has no views";

            return false;
        }

        return true;
    }

    /**
     * @brief 캡처 모드에서 이번 프레임 카메라를 맞추고, 뷰의 마지막 프레임이면 PNG를 저장합니다.
     */
    bool Game::FGameApplication::UpdateCapture(bool BeforeDraw) {
        const Uint64 Frames{std::max<Uint64>(1, mCapture.mFramesPerView)};

        if (mCaptureFrame < mCapture.mWarmupFrames) {
            if (!BeforeDraw) {
                ++mCaptureFrame;
            }

            return false;
        }

        const Uint64 Step{mCaptureFrame - mCapture.mWarmupFrames};
        const Uint64 Index{Step / Frames};

        if (Index >= mCaptureViews.size()) {
            return true;
        }

        const FCaptureView& View{mCaptureViews[Index]};

        if (BeforeDraw) {
            Engine::UWorld* World{mEngine.GetWorld()};
            Engine::UCameraComponent* Camera{World != nullptr ? World->GetActiveCamera() : nullptr};
            Engine::AActor* Owner{Camera != nullptr ? Camera->GetOwner() : nullptr};

            if (!View.mGameCamera && Owner != nullptr) {
                Owner->SetActorTransform(FTransform{View.mLocation, FQuat{FRotator{View.mPitch, View.mYaw, 0.0f}}, FVector{1.0f, 1.0f, 1.0f}});

                // 뷰는 Tick 중에 만든 카메라 매니저 캐시에서 나오므로, 옮긴 카메라로 캐시를 다시 만듭니다.
                if (Engine::APlayerCameraManager* Manager{World->GetPlayerCameraManager()}) {
                    Manager->UpdateCamera(Core::FTime{});
                }
            }

            return false;
        }

        if (Step % Frames == Frames - 1) {
            const std::filesystem::path Path{mCapture.mDirectory / (View.mName + ".png")};
            const bool Saved{mRenderer.SaveRenderTargetPng(mViewport->GetRenderTarget(), Path)};

            MACAW_LOG(LogGame, Log, "Capture '{}' {}.", Core::FilePath::ToGenericUtf8(Path), Saved ? "saved" : "FAILED");
        }

        ++mCaptureFrame;

        return Index + 1 >= mCaptureViews.size() && Step % Frames == Frames - 1;
    }

    bool Game::FGameApplication::StartStandalone(const Core::FString& Scene, Core::FString& Error) {
        if (!Game::LoadRuntimeWorld(mEngine, mProject, Scene, Engine::ENetMode::Standalone, Error)) {
            return false;
        }
        if (auto* Instance{mEngine.GetWorld()->GetGameInstance()}) {
            Instance->SetSessionValue("CrowdGame.Nickname", mRoomBrowser.GetNickname());
        }
        if (!mGameClient.SetWorld(mEngine.GetWorldHandle()) || !mEngine.GetWorld()->BeginPlay()) {
            Error = "Cannot start the game world.";
            return false;
        }
        mRoomBrowser.Close();
        MACAW_LOG(LogGame, Log, "Game world started from '{}'.", Scene);
        return true;
    }

    bool Game::FGameApplication::OpenNetworkConnection(std::string_view Endpoint, Core::FString& Error) {
        Core::FString Host{};
        std::uint16_t Port{};
        if (!Game::ParseNetworkEndpoint(Endpoint, Host, Port)) {
            Error = "서버 주소가 올바르지 않습니다.";
            return false;
        }
        mServerConnection = mNetDriver.Connect(Host, Port, Error);
        if (mServerConnection == nullptr) {
            return false;
        }

        if (!mServerConnection->Queue(Game::ENetMessage::Hello, Game::NetProtocolVersion)) {
            Error = "Cannot send the server login request.";
            return false;
        }
        mConnectedEndpoint = Endpoint;
        return true;
    }

    bool Game::FGameApplication::LoadNetworkScene(std::string_view Offer, Core::FString& Error) {
        Core::FString Scene{};
        Core::FString LocalMap{};
        if (!PrepareNetworkScene(Offer, Scene, LocalMap, Error) || !Game::LoadRuntimeWorld(mEngine, mProject, Scene, Engine::ENetMode::Client, Error)) {
            return false;
        }
        return JoinNetworkScene(Scene, LocalMap, Error);
    }

    bool Game::FGameApplication::PrepareNetworkScene(std::string_view Offer, Core::FString& Scene, Core::FString& LocalMap, Core::FString& Error) {
        Scene = Offer.substr(0, Offer.find('\n'));
        LocalMap = Game::DescribeNetMap(mProject, Scene, Error);
        if (LocalMap.empty()) {
            return false;
        }
        if (LocalMap != Offer) {
            Error = NetworkMapMismatch;
            return false;
        }

        if (const auto* Defaults{mProject.GetDefaultPlayerCharacter()}) {
            auto& Assets{*mProject.GetAssets()};
            Core::FString AnimationError{};
            Assets.LoadSkeletalMesh(Core::FilePath::FromUtf8(Defaults->mMesh), AnimationError);
            Assets.LoadSkeleton(Core::FilePath::FromUtf8(Defaults->mSkeleton), AnimationError);
            if (const auto* Graph{Assets.LoadAnimGraph(Core::FilePath::FromUtf8(Defaults->mAnimGraph), AnimationError)}) {
                LoadAnimationGraphAssets(Assets, *Graph);
            }
        }
        return true;
    }

    bool Game::FGameApplication::JoinNetworkScene(const Core::FString& Scene, const Core::FString& LocalMap, Core::FString& Error) {
        Game::FNetMessage Joined{};
        if (!mServerConnection->Queue(Game::ENetMessage::Ready, LocalMap)) {
            Error = "Cannot confirm the server map.";
            return false;
        }
        if (!WaitForServerMessage(*mServerConnection, {Game::ENetMessage::Joined}, Joined, Error)) {
            return false;
        }

        if (!mServerConnection->Queue(Game::ENetMessage::SetNickname, mRoomBrowser.GetNickname())) {
            Error = "Cannot send the nickname.";
            return false;
        }
        Game::FPlayerControllerState ControllerState{};
        if (!Game::DecodePlayerControllerState(Joined.mPayload, ControllerState)) {
            Error = "Server returned an invalid player controller assignment.";
            return false;
        }
        if (!mClientSession.Start(*mEngine.GetWorld(), ControllerState)) {
            Error = "Cannot create the replicated player controller and camera.";
            return false;
        }
        if (!mGameClient.SetWorld(mEngine.GetWorldHandle())) {
            Error = "Cannot connect the new game scene.";
            return false;
        }

        mVisualReadyWorld = nullptr;
        mRoomBrowser.Close();
        MACAW_LOG(LogGame, Log, "Joined server scene '{}' with controller {} ({}).", Scene, ControllerState.mControllerId.ToString(), ControllerState.mClassName);
        return true;
    }

    bool Game::FGameApplication::StartNetworkIntro(std::string_view Offer, const Core::FString& Ending, Core::FString& Error) {
        const Core::FString Target{Offer.substr(0, Offer.find('\n'))};
        Core::FString Missing{};
        // 게임 맵으로 갈 때는 인트로를, 경기가 끝나 로비로 돌아갈 때는(Ending이 있으면) 엔딩을 재생합니다.
        const bool PlayEnding{Ending == "Hunter" || Ending == "Hider"};
        if (PlayEnding || Target == mProject.GetMultiplayerLobbyScene()) mClientSession.ClearLoadingRole();
        if ((!PlayEnding && Target == mProject.GetMultiplayerLobbyScene()) ||mProject.GetAssets()->ResolvePath(Core::FilePath::FromUtf8(IntroScene), Missing).empty()) {
            return false;
        }

        Core::FString Scene{};
        Core::FString LocalMap{};
        if (!PrepareNetworkScene(Offer, Scene, LocalMap, Error) || !Game::LoadRuntimeWorld(mEngine, mProject, IntroScene, Engine::ENetMode::Standalone, Error)) {
            return false;
        }
        if (auto* Instance{mEngine.GetWorld()->GetGameInstance()}) {
            ClearPreloadValues(*Instance);
            Instance->SetSessionValue("CrowdGame.Nickname", mRoomBrowser.GetNickname());
            Instance->SetSessionValue(PreloadSceneKey, Scene);
            Instance->SetSessionValue(PreloadNetworkKey, "1");
            Instance->SetSessionValue("Macaw.Loading.Role", mClientSession.GetLoadingRole());
            if (PlayEnding) {
                Instance->SetSessionValue(EndingKey, Ending);
            }
        }
        mPreloadMap = LocalMap;
        if (!mGameClient.SetWorld(mEngine.GetWorldHandle()) || !mEngine.GetWorld()->BeginPlay()) {
            mPreloadMap.clear();
            Error = "Cannot start the cinematic scene.";
            return false;
        }
        mRoomBrowser.Close();
        MACAW_LOG(LogGame, Log, "Playing the {} cinematic while '{}' loads.", PlayEnding ? "ending" : "intro", Scene);
        return true;
    }

    bool Game::FGameApplication::UpdatePreload(Core::FString& Error) {
        const Engine::FWorldContext* Context{mEngine.GetWorldContext(mEngine.GetWorldHandle())};
        if (Context != nullptr && Context->IsLoadingScene() && mPreload != nullptr) {
            // 장면 전환은 에셋 캐시를 비우므로 읽던 맵은 버립니다(시네마틱 도중 다른 씬으로 나간 경우).
            CancelPreload();
        }
        Engine::UWorld* World{Context != nullptr && !Context->IsLoadingScene() ? Context->GetWorld() : nullptr};
        Engine::UGameInstance* Instance{World != nullptr ? World->GetGameInstance() : nullptr};
        if (Instance == nullptr) {
            return true;
        }

        if (mPreload == nullptr) {
            Core::FString Scene{};
            if (!Instance->TryGetSessionValue(PreloadSceneKey, Scene) || Scene.empty()) {
                return true;
            }
            Instance->RemoveSessionValue(PreloadSceneKey);
            Instance->RemoveSessionValue(PreloadReadyKey);
            Instance->RemoveSessionValue(PreloadErrorKey);

            Asset::FAssetManager* Assets{mProject.GetAssets()};
            Core::FString StartError{};
            const std::filesystem::path Path{Assets->ResolvePath(Core::FilePath::FromUtf8(Scene), StartError)};
            auto Job{std::make_unique<Engine::FSceneLoadJob>()};
            if (Path.empty() || !Job->Start(Path, &mProject, Assets, &mEngine.GetPhysicsRuntime(), &mEngine.GetClothingSystem(), Engine::EWorldType::Game)) {
                Error = Path.empty() ? StartError : Job->GetError();
                Instance->SetSessionValue(PreloadErrorKey, Error);
                MACAW_LOG(LogGame, Warning, "Cannot preload '{}'. {}", Scene, Error);
                return mPreloadMap.empty();
            }
            mPreload = std::move(Job);
            mPreloadScene = Scene;
            MACAW_LOG(LogGame, Log, "Preloading '{}' behind the cinematic.", Scene);
        }

        mPreload->Step(PreloadBudgetMilliseconds);
        Instance->SetSessionValue(PreloadProgressKey, std::format("{:.3f}", mPreload->GetProgress()));
        if (mPreload->HasFailed()) {
            Error = mPreload->GetError();
            Instance->SetSessionValue(PreloadErrorKey, Error);
            MACAW_LOG(LogGame, Warning, "Cannot preload '{}'. {}", mPreloadScene, Error);
            mPreload.reset();
            return mPreloadMap.empty();
        }
        if (!mPreload->IsReady()) {
            return true;
        }
        Instance->SetSessionValue(PreloadReadyKey, "1");
        if (Core::FString Commit{}; !Instance->TryGetSessionValue(PreloadCommitKey, Commit) || Commit != "1") {
            return true;
        }

        std::unique_ptr<Engine::FWorldContext> Loaded{mPreload->TakeContext()};
        mPreload.reset();
        const Core::FString Scene{std::exchange(mPreloadScene, {})};
        const Core::FString LocalMap{std::exchange(mPreloadMap, {})};
        ClearPreloadValues(*Instance);
        mPlatform.ReleaseMouseCapture();

        if (LocalMap.empty()) {
            // 싱글: 같은 게임 인스턴스에 장착하므로 로비에서 고른 설정(세션 값)이 그대로 남습니다.
            if (!mEngine.AdoptPreloadedScene(std::move(Loaded), Scene, Error) || !mGameClient.SetWorld(mEngine.GetWorldHandle())) {
                if (Error.empty()) {
                    Error = "Cannot connect the new game scene.";
                }
                return false;
            }
            MACAW_LOG(LogGame, Log, "Game world started from preloaded '{}'.", Scene);
            return true;
        }

        // 멀티: 시네마틱 월드를 지우고 다 읽은 맵을 클라이언트 월드로 붙인 뒤 서버에 Ready를 보냅니다.
        if (Loaded == nullptr || !Loaded->SetNetMode(Engine::ENetMode::Client)) {
            Error = "Cannot initialize the preloaded world network mode.";
            return false;
        }
        Loaded->GetTransitionState().mCurrentScenePath = Scene;
        ClearGameWorld();
        if (!mEngine.ReplaceWorld(std::move(Loaded))) {
            Error = "Cannot start the preloaded game world.";
            return false;
        }
        return JoinNetworkScene(Scene, LocalMap, Error);
    }

    bool Game::FGameApplication::IsCinematicLoading(Engine::UWorld& World) {
        // 시네마틱 씬은 연출 액터로 알아봅니다. 다른 월드는 바뀔 때만 찾고, 시네마틱 월드는 작아서 매번 다시 확인합니다.
        if (mCheckedWorld != &World || mIsCinematicWorld) {
            mCheckedWorld = &World;
            mIsCinematicWorld = World.FindActor("Cinematic Director") != nullptr;
        }
        Core::FString Ready{};
        const auto* Instance{World.GetGameInstance()};
        if (Instance == nullptr || !mIsCinematicWorld || (Instance->TryGetSessionValue(CinematicReadyKey, Ready) && Ready == "1")) {
            mCinematicWaitStart.reset();
            return false;
        }
        const auto Now{std::chrono::steady_clock::now()};
        if (!mCinematicWaitStart) {
            mCinematicWaitStart = Now;
        }
        // Keep the cover until the cinematic explicitly reports visual readiness; elapsed time is not readiness.
        return true;
    }

    void Game::FGameApplication::CancelPreload() {
        if (mPreload != nullptr) {
            mPreload->Cancel();
            mPreload.reset();
        }
        mPreloadScene.clear();
        mPreloadMap.clear();
    }

    void Game::FGameApplication::ClearGameWorld() {
        mChat.Close(mPlatform.GetWindowHandle());
        mPausedWorld = {};
        mCheckedWorld = nullptr;
        mVisualReadyWorld = nullptr;
        mPlatform.ReleaseMouseCapture();
        mGameClient.SetWorld({});
        const auto Handle{mEngine.GetWorldHandle()};
        if (Handle.IsValid()) {
            mEngine.DestroyWorld(Handle);
        }
    }

    void Game::FGameApplication::LeaveRoom(Core::FString Reason) {
        if (!Reason.empty()) {
            Core::ErrorHandler::Report("Room", Reason, Core::ErrorHandler::EErrorLevel::Warning);
        }

        CancelPreload();
        CloseGameMenu();
        ResetRoomConnection();
        ClearGameWorld();
        Engine::FAudioSystem::Get().StopMusic();
        mRoomBrowser.ShowServer();
        Core::FString Error{};
        if (OpenNetworkConnection(mConnectedEndpoint, Error)) {
            mRoomRequest = Game::ENetMessage::Hello;
            mRoomDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            if (mProject.ShouldShowRuntimeDiagnostics()) {
                mRoomReturnStatus = std::move(Reason);
            } else if (Reason == NetworkMapMismatch) {
                mRoomReturnStatus = NetworkMapMismatchStatus;
            }
            mRoomBrowser.SetStatus("방 목록을 불러오는 중", true);
        } else {
            ResetRoomConnection();
            ReportRoomFailure(std::move(Error));
        }
    }

    bool Game::FGameApplication::RunRoomBrowserFrame(Core::FTime DeltaTime, bool BlockInput, Core::FString& Error) {
        PollRoomBrowser();
        if (!mRoomBrowser.IsOpen()) {
            mTimer.Tick();
            return true;
        }
        PlayAppMusic("Audio/Music/MUS_MainMenu_01.mp3", 0.3f);

        const Core::FScopedStatFrame StatFrame{};
        mEngine.Tick(DeltaTime, false);
        mRenderer.BeginFrame(mPlatform.GetWidth(), mPlatform.GetHeight());
        if (!mViewport->Resize(mPlatform.GetWidth(), mPlatform.GetHeight())) {
            Error = "Cannot resize the game viewport.";
            return false;
        }
        mMenuDrawList.Clear();
        const auto Command{mRoomBrowser.Draw(mMenuDrawList, mViewport->GetSize(), mPlatform.GetInput(), !BlockInput, mPlatform.GetWindowHandle(), mRenderer)};
        mRenderer.RenderViewportUI(mViewport->GetRenderTarget(), mMenuDrawList, mViewport->GetSize());
        const auto MenuAction{DrawGameMenu(DeltaTime)};
        if (!mRenderer.CopyToBackBuffer(mViewport->GetRenderTarget())) {
            Error = "Cannot display the game viewport.";
            return false;
        }
        mRenderer.Present();
        RunGameMenuAction(MenuAction);
        HandleRoomCommand(Command);
        return true;
    }

    void Game::FGameApplication::HandleRoomCommand(const Game::FRoomBrowser::FCommand& Command) {
        using EAction = Game::FRoomBrowser::EAction;
        Game::ENetMessage Request{};
        switch (Command.mAction) {
        case EAction::None:
            return;
        case EAction::Quit:
            PostMessageW(mPlatform.GetWindowHandle(), WM_CLOSE, 0, 0);
            return;
        case EAction::Settings:
            OpenGameMenu(false);
            return;
        case EAction::Disconnect:
            ResetRoomConnection();
            return;
        case EAction::SinglePlayer: {
            Core::FString Error{};
            ResetRoomConnection();
            ShowLoadingFrame("로비를 불러오는 중");
            if (!StartStandalone(mProject.GetMultiplayerLobbyScene(), Error)) {
                mRoomBrowser.ShowTitle();
                ReportRoomFailure(std::move(Error));
            }
            mTimer.Tick();
            return;
        }
        case EAction::Connect: {
            Core::FString Error{};
            ResetRoomConnection();
            if (!OpenNetworkConnection(Command.mPayload, Error)) {
                ResetRoomConnection();
                ReportRoomFailure(std::move(Error), "서버에 연결하지 못했습니다.");
                return;
            }
            Request = Game::ENetMessage::Hello;
            break;
        }
        case EAction::Refresh:
            Request = Game::ENetMessage::ListRooms;
            break;
        case EAction::Create:
            Request = Game::ENetMessage::CreateRoom;
            break;
        case EAction::Join:
            Request = Game::ENetMessage::JoinRoom;
            break;
        }

        if (Request != Game::ENetMessage::Hello && (mServerConnection == nullptr || !mServerConnection->Queue(Request, Command.mPayload))) {
            ResetRoomConnection();
            mRoomBrowser.ShowServer();
            mRoomBrowser.SetStatus("서버에 요청을 보내지 못했습니다.");
            return;
        }
        mRoomRequest = Request;
        const bool Entering{Request == Game::ENetMessage::CreateRoom || Request == Game::ENetMessage::JoinRoom};
        mRoomDeadline = std::chrono::steady_clock::now() + (Request == Game::ENetMessage::CreateRoom ? std::chrono::seconds{60} : std::chrono::seconds{10});
        mRoomBrowser.SetStatus(Entering ? "방에 입장하는 중" : "방 목록을 불러오는 중", true);
    }

    void Game::FGameApplication::PollRoomBrowser() {
        if (mServerConnection == nullptr) {
            return;
        }
        Core::FString Error{};
        const char* Status{};
        Game::FNetMessage Message{};
        if (!mServerConnection->Poll()) {
            Status = "서버 연결이 끊겼습니다.";
        } else if (!mServerConnection->Read(Message)) {
            if (mRoomRequest == Game::ENetMessage{} || std::chrono::steady_clock::now() < mRoomDeadline) {
                return;
            }
            Status = "서버가 응답하지 않습니다.";
        } else if (Message.mType == Game::ENetMessage::RoomList && (mRoomRequest == Game::ENetMessage::Hello || mRoomRequest == Game::ENetMessage::ListRooms)) {
            if (mRoomBrowser.SetRooms(Message.mPayload)) {
                mRoomRequest = {};
                mRoomBrowser.ShowRooms(std::exchange(mRoomReturnStatus, {}));
                return;
            }
            Error = "서버에서 잘못된 방 목록을 받았습니다.";
        } else if (Message.mType == Game::ENetMessage::Welcome && (mRoomRequest == Game::ENetMessage::CreateRoom || mRoomRequest == Game::ENetMessage::JoinRoom || mRoomRequest == Game::ENetMessage::Hello)) {
            mIsRoomConnection = mRoomRequest != Game::ENetMessage::Hello;
            mRoomRequest = {};
            ShowLoadingFrame("장면을 불러오는 중");
            if (LoadNetworkScene(Message.mPayload, Error)) {
                return;
            }
            ClearGameWorld();
        } else if (Message.mType == Game::ENetMessage::RoomError) {
            mRoomRequest = {};
            mRoomBrowser.SetStatus(std::move(Message.mPayload));
            return;
        } else {
            Error = Message.mType == Game::ENetMessage::Rejected ? std::move(Message.mPayload) : Core::FString{"서버의 방 응답을 처리할 수 없습니다."};
        }
        ResetRoomConnection();
        mRoomBrowser.ShowServer();
        if (Status != nullptr) {
            mRoomBrowser.SetStatus(Status);
        } else {
            const char* FailureStatus{Error == NetworkMapMismatch ? NetworkMapMismatchStatus : ""};
            ReportRoomFailure(std::move(Error), FailureStatus);
        }
    }

    void Game::FGameApplication::ResetRoomConnection() {
        mChat.Reset(mPlatform.GetWindowHandle());
        mClientSession.ClearChatHistory();
        mClientSession.ClearLoadingRole();
        mRoomBrowser.SetLoadingRole({});
        mServerConnection.reset();
        mRoomRequest = {};
        mRoomReturnStatus.clear();
        mIsRoomConnection = false;
    }

    void Game::FGameApplication::ReportRoomFailure(Core::FString Error, const char* Status) {
        Core::ErrorHandler::Report("Room", Error, Core::ErrorHandler::EErrorLevel::Warning);
        mRoomBrowser.SetStatus(mProject.ShouldShowRuntimeDiagnostics() ? std::move(Error) : Status);
    }

    void Game::FGameApplication::PlayAppMusic(const char* Path, float Volume) {
        auto* Assets{mProject.GetAssets()};
        if (Assets == nullptr) {
            return;
        }
        Core::FString Error{};
        const auto Resolved{Assets->ResolvePath(Core::FilePath::FromUtf8(Path), Error)};
        auto& Audio{Engine::FAudioSystem::Get()};
        if (Resolved.empty() || Audio.GetMusicPath() == Resolved) {
            return;
        }
        Audio.PlayMusic(Resolved, Volume, true, 0.0f);
    }

    bool Game::FGameApplication::CanUseChat() const {
        if (mServerConnection == nullptr || mRoomBrowser.IsOpen() || mGameMenu.IsOpen() || !mPreloadMap.empty() || !mCapture.mDirectory.empty() || mClientSession.IsTravelPending() || mLocalLoadingPending || !mVisualAssetsReady || mVisualReadyWorld == nullptr) {
            return false;
        }

        const auto* Context{mEngine.GetWorldContext(mEngine.GetWorldHandle())};
        return Context != nullptr && !Context->IsLoadingScene() && Context->GetWorld() == mVisualReadyWorld;
    }

    bool Game::FGameApplication::UpdateChatInput(bool Minimized) {
        const Core::FInput& Input{mPlatform.GetInput()};
        const HWND Window{mPlatform.GetWindowHandle()};
        const bool WasOpen{mChat.IsOpen()};
        if (Minimized || !Input.IsFocused() || Input.LostFocusThisFrame() || !CanUseChat()) {
            mChat.Close(Window);
            return WasOpen;
        }
        if (WasOpen) {
            mChat.UpdateInput(Window, Input, *mServerConnection, mClientSession.GetChatHistory().size());
            return true;
        }
        if (Input.WasPressed(Core::EKey::Y) && !Input.IsDown(Core::EKey::Control) && !Input.IsDown(Core::EKey::Alt) && !Input.WasPressed(Core::EKey::Escape)) {
            mChat.Open();
            mPlatform.ReleaseMouseCapture();
            return true;
        }
        return false;
    }

    bool Game::FGameApplication::UpdateMenuInput(bool Minimized) {
        if (mDisplayPreview.IsExpired()) {
            RevertDisplayMode();
        }

        const Core::FInput& Input{mPlatform.GetInput()};
        if (Minimized || !Input.IsFocused() || !mCapture.mDirectory.empty()) {
            return mGameMenu.IsOpen();
        }

        bool Start{};
        bool Back{Input.WasPressed(Core::EKey::Escape)};
        for (Index_t Pad{}; Pad < Core::FInput::MaxGamepads; ++Pad) {
            Start |= Input.WasGamepadButtonPressed(Pad, Core::EGamepadButton::Start);
            Back |= mGameMenu.IsOpen() && Input.WasGamepadButtonPressed(Pad, Core::EGamepadButton::East);
        }
        if (mGameMenu.IsOpen()) {
            if (Start || Back) {
                if (mDisplayPreview.IsActive()) {
                    RevertDisplayMode();
                } else if (mGameMenu.Back()) {
                    CloseGameMenu();
                }
            }
            return true;
        }

        if (mRoomBrowser.IsOpen()) {
            if (Start) {
                OpenGameMenu(false);
                return true;
            }
        } else if (Start || Back) {
            const auto* Context{mEngine.GetWorldContext(mEngine.GetWorldHandle())};
            if (Context != nullptr && Context->GetWorld() != nullptr && !Context->IsLoadingScene()) {
                OpenGameMenu(true);
            }
            return true;
        }

        return false;
    }

    void Game::FGameApplication::OpenGameMenu(bool InGame) {
        mRoomBrowser.CancelNicknameInput(mPlatform.GetWindowHandle());
        mGameMenu.Open(InGame, mGameSettings.mDisplay);
        mPlatform.ReleaseMouseCapture();
        POINT Pointer{};
        RECT Client{};
        const HWND Window{mPlatform.GetWindowHandle()};
        if (GetCursorPos(&Pointer) && ScreenToClient(Window, &Pointer) && GetClientRect(Window, &Client) && PtInRect(&Client, Pointer)) {
            SetCursor(nullptr);
        }

        if (InGame && mServerConnection == nullptr) {
            auto* World{mEngine.GetWorld()};
            if (World != nullptr && World->GetPlayState() == Engine::EWorldPlayState::Playing && World->SetPaused(true)) {
                mPausedWorld = mEngine.GetWorldHandle();
            }
        }
    }

    void Game::FGameApplication::CloseGameMenu() {
        if (!mGameMenu.IsOpen()) {
            return;
        }
        if (mDisplayPreview.IsActive()) {
            RevertDisplayMode();
        }
        if (auto* World{mPausedWorld.IsValid() ? mEngine.GetWorld(mPausedWorld) : nullptr}) {
            World->SetPaused(false);
        }
        mPausedWorld = {};
        mGameMenu.Close();
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    }

    Game::FGameMenu::EAction Game::FGameApplication::DrawGameMenu(Core::FTime DeltaTime) {
        using EAction = Game::FGameMenu::EAction;

        if (mGameSettings.mShowFps) {
            const float Seconds{DeltaTime.GetBase()};
            mSmoothedFrameSeconds = mSmoothedFrameSeconds > 0.0f ? std::lerp(mSmoothedFrameSeconds, Seconds, std::clamp(Seconds * 6.0f, 0.0f, 1.0f)) : Seconds;
        } else {
            mSmoothedFrameSeconds = 0.0f;
        }
        if (!mGameMenu.IsOpen() && mSmoothedFrameSeconds <= 0.0f) {
            return EAction::None;
        }

        mMenuDrawList.Clear();
        const FVector2 Size{mViewport->GetSize()};
        EAction Action{};
        if (mGameMenu.IsOpen()) {
            POINT Point{};
            FVector2 Pointer{-1.0f, -1.0f};
            if (GetCursorPos(&Point) && ScreenToClient(mPlatform.GetWindowHandle(), &Point)) {
                Pointer = {static_cast<float>(Point.x), static_cast<float>(Point.y)};
            }
            const Int32 PreviewSeconds{mDisplayPreview.GetRemainingSeconds()};
            const Game::FGameSettings Previous{mGameSettings};
            const bool CanReturn{mIsRoomConnection || !mProject.GetMultiplayerLobbyScene().empty()};
            Action = mGameMenu.Draw(mMenuDrawList, Size, Pointer, mPlatform.GetInput(), DeltaTime.GetBase(), mGameSettings, mServerConnection != nullptr, CanReturn, PreviewSeconds, mPlatform.GetWindowHandle());
            if (mGameSettings != Previous) {
                ApplyGameSettings(&Previous);
                mSettingsSaveTime = std::chrono::steady_clock::now() + std::chrono::milliseconds{450};
            }
        }

        if (mGameSettings.mShowFps && mSmoothedFrameSeconds > 0.0f) {
            const Engine::FWidgetRect Bounds{Size.x - 139.0f, 9.0f, 130.0f, 31.0f};
            mMenuDrawList.AddSolidRect(Bounds, {0.04f, 0.035f, 0.035f, 0.86f}, 14);
            mMenuDrawList.AddText(Bounds, std::format("{:.0f} FPS", 1.0f / mSmoothedFrameSeconds), 18.0f, {1.0f, 0.9f, 0.76f, 1.0f}, Engine::EWidgetHorizontalAlignment::Center, Engine::EWidgetVerticalAlignment::Center, 15);
        }
        mRenderer.RenderViewportUI(mViewport->GetRenderTarget(), mMenuDrawList, Size);
        return Action;
    }

    void Game::FGameApplication::RunGameMenuAction(Game::FGameMenu::EAction Action) {
        using EAction = Game::FGameMenu::EAction;

        switch (Action) {
        case EAction::None:
            break;
        case EAction::Close:
            CloseGameMenu();
            break;
        case EAction::ReturnToTitle:
            CloseGameMenu();
            if (mIsRoomConnection) {
                LeaveRoom({});
            } else {
                ResetRoomConnection();
                ClearGameWorld();
                Engine::FAudioSystem::Get().StopMusic();
                mRoomBrowser.ShowTitle();
            }
            break;
        case EAction::Quit:
            PostMessageW(mPlatform.GetWindowHandle(), WM_CLOSE, 0, 0);
            break;
        case EAction::PreviewDisplay: {
            Core::FString Error{};
            if (mDisplayPreview.Begin(mPlatform.GetWindowHandle(), mGameMenu.GetDisplayDraft(), Error)) {
                mGameMenu.SetStatus({});
            } else {
                mGameMenu.ResetDisplayDraft(mGameSettings.mDisplay);
                mGameMenu.SetStatus(std::move(Error));
            }
            break;
        }
        case EAction::KeepDisplay:
            mDisplayPreview.Keep();
            mGameSettings.mDisplay = mGameMenu.GetDisplayDraft();
            SaveGameSettings();
            break;
        case EAction::RevertDisplay:
            RevertDisplayMode();
            break;
        }
    }

    void Game::FGameApplication::RevertDisplayMode() {
        mDisplayPreview.Revert(mPlatform.GetWindowHandle());
        mGameMenu.ResetDisplayDraft(mGameSettings.mDisplay);
    }

    void Game::FGameApplication::ApplyGameSettings(const Game::FGameSettings* Previous) {
        auto& Settings{mGameSettings};
        mRenderer.SetVSyncEnabled(Settings.mVSync != 0);
        mRenderer.SetMeshLodEnabled(Settings.mMeshLod != 0);
        mRenderer.SetHzbOcclusionEnabled(Settings.mOcclusionCulling != 0);
        mRenderer.SetDepthPrepassEnabled(Settings.mDepthPrepass != 0);
        mRenderer.SetSkinCacheEnabled(Settings.mSkinCache != 0);
        if ((Previous == nullptr || Previous->mTextureFilter != Settings.mTextureFilter) && !mRenderer.SetTextureAnisotropy(1u << Settings.mTextureFilter)) {
            Settings.mTextureFilter = Previous != nullptr ? Previous->mTextureFilter : 0;
            mGameMenu.SetStatus("텍스처 필터를 적용하지 못했습니다.");
        }
        Settings.ApplyToViewport(mGameClient);
        mRenderer.SetShadowSettings(Settings.GetShadows(mRenderer.GetShadowSettings()));
        Settings.ApplyAudio();
        Settings.ApplyToInput(mPlatform.GetInput());
    }

    void Game::FGameApplication::SaveGameSettings() {
        mSettingsSaveTime = {};
        Core::FString Error{};
        if (!mGameSettings.Save(mSettingsPath, Error)) {
            mGameMenu.SetStatus("설정 파일을 저장하지 못했습니다.");
            MACAW_LOG(LogGame, Warning, "Cannot save game settings. {}", Error);
        }
    }

    void Game::FGameApplication::LimitFrameRate(std::chrono::steady_clock::time_point FrameStart) const {
        const Int32 Limit{Game::GetGameFrameLimit(mGameSettings.mFrameLimit)};
        if (Limit > 0) {
            const auto FrameDuration{std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>{1.0 / Limit})};
            std::this_thread::sleep_until(FrameStart + FrameDuration);
        }
    }

    void Game::FGameApplication::ShowLoadingFrame(const Core::FString& Message) {
        PlayAppMusic(LoadingMusic, LoadingMusicVolume);
        if (mPlatform.IsMinimized()) {
            return;
        }
        mRenderer.BeginFrame(mPlatform.GetWidth(), mPlatform.GetHeight());
        if (!mViewport->Resize(mPlatform.GetWidth(), mPlatform.GetHeight())) {
            return;
        }
        mMenuDrawList.Clear();
        Core::FString Role{mServerConnection != nullptr ? mClientSession.GetLoadingRole() : Core::FString{}};
        if (mServerConnection == nullptr) {
            if (auto* World{mEngine.GetWorld()}; World != nullptr && World->GetGameInstance() != nullptr) {
                World->GetGameInstance()->TryGetSessionValue("Macaw.Loading.Role", Role);
            }
        }
        mRoomBrowser.SetLoadingRole(Role);
        mRoomBrowser.DrawLoading(mMenuDrawList, mViewport->GetSize(), Message, mPlatform.GetInput());
        mRenderer.RenderViewportUI(mViewport->GetRenderTarget(), mMenuDrawList, mViewport->GetSize());
        if (mRenderer.CopyToBackBuffer(mViewport->GetRenderTarget())) {
            mRenderer.Present();
        }
    }

    /**
     * @brief 게임 실행 실패를 로그에 기록합니다.
     */
    int Game::FGameApplication::ReportFailure(const Core::FString& Error) const {
        Core::ErrorHandler::Report("Game", Error, Core::ErrorHandler::EErrorLevel::Error);

        return 1;
    }

    /**
     * @brief 메시지 처리기, 뷰포트, 엔진, 렌더러와 창을 역순으로 정리합니다.
     */
    void Game::FGameApplication::Shutdown() {
        mChat.Close(mPlatform.GetWindowHandle());
        CancelPreload();
        if (mSettingsSaveTime != std::chrono::steady_clock::time_point{}) {
            SaveGameSettings();
        }
        mServerConnection.reset();
        mPlatform.GetInput().SetGameInputEnabled(false);
        mViewport.reset();
        mGameClient.SetWorld({});
        mGameClient.SetServerDebugSnapshot(nullptr);
        mEditorChannel.Close();
        mServerWorld = {};
        mEngine.Shutdown();
        mEngine.SetProject(nullptr);
        mRenderer.Shutdown();
        mPlatform.Shutdown();
    }

}
