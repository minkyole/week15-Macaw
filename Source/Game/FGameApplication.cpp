/**
 * @file FGameApplication.cpp
 * @brief 내보낸 프로젝트의 시작 장면을 에디터 없이 실행하는 게임 애플리케이션입니다.
 * @ingroup Game
 */

#include "FGameApplication.h"
#include "GameRuntime.h"
#include "Asset/Animation/UAnimGraph.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "Core/Guid.h"
#include "Core/Log/Log.h"
#include "Core/Stats.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/AActor.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/APlayerController.h"
#include "Engine/Component/UCameraComponent.h"
#include "Engine/FWorldContext.h"
#include "Engine/Landscape/ALandscape.h"
#include "Engine/SceneSerializer.h"
#include "Engine/UWorld.h"
#include "Network/NetProtocol.h"

#include <chrono>
#include <fstream>
#include <sstream>
#include <thread>

namespace Game {

    DEFINE_LOG_CATEGORY_STATIC(LogGame, Log, All);

    namespace {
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

        bool WaitForServerMessage(Game::FNetConnection& Connection, Game::ENetMessage Expected, Game::FNetMessage& Message, Core::FString& Error) {
            const auto Deadline{std::chrono::steady_clock::now() + std::chrono::seconds{10}};
            while (std::chrono::steady_clock::now() < Deadline) {
                if (!Connection.Poll()) {
                    Error = "The server closed the connection during login.";
                    return false;
                }
                if (Connection.Read(Message)) {
                    if (Message.mType == Expected) {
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
        Core::FString Error{};

        MACAW_LOG(LogGame, Log, "Opening game project '{}'.", Core::FilePath::ToGenericUtf8(Options.mProjectFile));

        if (!Initialize(Options, Error)) {
            MACAW_LOG(LogGame, Error, "Cannot initialize game project '{}'. {}", Core::FilePath::ToGenericUtf8(Options.mProjectFile), Error);

            return ReportFailure(Error);
        }

        mTimer.Tick();

        while (mPlatform.PumpMessages() && !mEditorChannel.IsStopRequested()) {
            const Core::FTime DeltaTime{mTimer.Tick()};
            const bool Minimized{mPlatform.IsMinimized()};
            Core::FInput& Input{mPlatform.GetInput()};
            Input.SetGameInputEnabled(!Minimized);
            if (mServerConnection != nullptr) {
                auto* World{mEngine.GetWorld()};
                if (World == nullptr || !mClientSession.Tick(*World, *mServerConnection, Input, DeltaTime.GetBase(), Error)) {
                    MACAW_LOG(LogGame, Warning, "{}", World != nullptr ? Error : "The client lost its game world.");
                    break;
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

            if (InputWorld != nullptr && InputWorld->GetPlayState() == Engine::EWorldPlayState::Playing) {
                mGameClient.ProcessInput(Input, DeltaTime.GetBase());
            }

            mEngine.Tick(DeltaTime, false);

            Engine::FWorldHandle Replacement{};
            Core::FString TransitionError{};
            const bool SceneChanged{mEngine.ProcessSceneTransition(mEngine.GetWorldHandle(), Replacement, TransitionError)};

            if (SceneChanged && !mGameClient.SetWorld(Replacement)) {
                return ReportFailure("Cannot connect the new game scene");
            }

            if (!TransitionError.empty()) {
                if (SceneChanged && mEngine.GetWorld() == nullptr) {
                    return ReportFailure(TransitionError);
                }

                Core::ErrorHandler::Report("Scene transition", TransitionError, Core::ErrorHandler::EErrorLevel::Warning);
            }

			const Engine::FWorldContext* ActiveContext{mEngine.GetWorldContext(mEngine.GetWorldHandle())};
			const bool LoadingScene{ActiveContext != nullptr && ActiveContext->IsLoadingScene()};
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

            if (Capturing && UpdateCapture(false)) {
                break;
            }

            if (!mRenderer.CopyToBackBuffer(mViewport->GetRenderTarget())) {
                return ReportFailure("Cannot display the game viewport");
            }

            mRenderer.Present();
        }

        Shutdown();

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

        mRenderer.SetProjectPaths(*mProject.GetAssets(), mProject.GetRootPath() / "Saved/ShaderCache", mProject.UsesForwardShading());
        mEngine.SetProject(&mProject);

        if (!mRenderer.Initialize(mPlatform.GetWindowHandle(), mPlatform.GetWidth(), mPlatform.GetHeight()) || !mEngine.Initialize(&mRenderer)) {
            Error = "Cannot initialize the game renderer or engine";

            return false;
        }

        Core::FString Scene{mProject.GetStartupScene()};
        const bool Standalone{Options.mHost.empty()};
        const bool Loaded{Standalone ? Game::LoadRuntimeWorld(mEngine, mProject, Scene, Engine::ENetMode::Standalone, Error) : LoadNetworkWorld(Options, Scene, Error)};
        if (!Loaded) {
            return false;
        }

        if (!mGameClient.SetWorld(mEngine.GetWorldHandle()) || (Standalone && !mEngine.GetWorld()->BeginPlay())) {
            Error = "Cannot start the game world";

            return false;
        }

        mViewport = std::make_unique<Engine::FSceneViewport>(&mRenderer, &mGameClient);

        MACAW_LOG(LogGame, Log, "Game world started from '{}'.", Scene);

        return true;
    }

    void Game::FGameApplication::UpdateMouseCapture(bool LoadingScene) {
        const Core::FInput& Input{mPlatform.GetInput()};

        if (Input.WasPressed(Core::EKey::Escape)) {
            mWantsMouseCapture = false;
        } else if (Input.WasPressed(Core::EKey::MouseLeft)) {
            mWantsMouseCapture = true;
        }

        const Engine::UWorld* World{mEngine.GetWorld()};
        const Engine::APlayerController* Controller{World != nullptr ? World->GetFirstPlayerController() : nullptr};
        const bool ControllerShowsCursor{Controller != nullptr && Controller->ShouldShowMouseCursor()};

        // 포커스를 잃으면 CaptureMouse가 스스로 풀고, 창으로 돌아오면 다시 잡습니다.
        if (mWantsMouseCapture && !ControllerShowsCursor && Input.IsFocused() && mCapture.mDirectory.empty() && !LoadingScene && !mPlatform.IsMinimized()) {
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

    bool Game::FGameApplication::LoadNetworkWorld(const Game::FLaunchOptions& Options, Core::FString& Scene, Core::FString& Error) {
        mServerConnection = mNetDriver.Connect(Options.mHost, Options.mPort, Error);
        if (mServerConnection == nullptr) {
            return false;
        }

        Game::FNetMessage Offer{};
        mServerConnection->Queue(Game::ENetMessage::Hello, Game::NetProtocolVersion);
        if (!WaitForServerMessage(*mServerConnection, Game::ENetMessage::Welcome, Offer, Error)) {
            return false;
        }

        const auto Separator{Offer.mPayload.find('\n')};
        Scene = Offer.mPayload.substr(0, Separator);
        const auto LocalMap{Game::DescribeNetMap(mProject, Scene, Error)};
        if (LocalMap.empty()) {
            return false;
        }
        if (LocalMap != Offer.mPayload) {
            Error = "Client map does not match the server map.";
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

        if (!Game::LoadRuntimeWorld(mEngine, mProject, Scene, Engine::ENetMode::Client, Error)) {
            return false;
        }
        Game::FNetMessage Joined{};
        mServerConnection->Queue(Game::ENetMessage::Ready, LocalMap);
        if (!WaitForServerMessage(*mServerConnection, Game::ENetMessage::Joined, Joined, Error)) {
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

        MACAW_LOG(LogGame, Log, "Joined server with controller {} ({}).", ControllerState.mControllerId.ToString(), ControllerState.mClassName);
        return true;
    }

    /**
     * @brief 오류를 기록하고 오류 대화상자를 표시합니다.
     */
    int Game::FGameApplication::ReportFailure(const Core::FString& Error) const {
        Core::ErrorHandler::Report("Game", Error, Core::ErrorHandler::EErrorLevel::Error);

        // 오프스크린 캡처는 화면에 아무것도 띄우지 않습니다.
        if (!mCapture.mDirectory.empty()) {
            return 1;
        }

        MessageBoxW(mPlatform.GetWindowHandle(), Core::FilePath::FromUtf8(Error).c_str(), L"Cannot Run Game", MB_OK | MB_ICONERROR);

        return 1;
    }

    /**
     * @brief 메시지 처리기, 뷰포트, 엔진, 렌더러와 창을 역순으로 정리합니다.
     */
    void Game::FGameApplication::Shutdown() {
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
