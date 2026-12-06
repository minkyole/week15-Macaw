/**
 * @file FPlayInEditorSession.cpp
 * @brief 편집 월드 복제와 PIE 실행 세션의 수명 관리에 대한 구현입니다.
 * @ingroup Editor
 */

#include "Editor/FPlayInEditorSession.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Core/Literals/UnitLiterals.h"
#include "Editor/FEditorViewport.h"
#include "FPlayInEditorWindow.h"
#include "FMultiplayerPlaySession.h"
#include "FGameMenu.h"
#include "GameRuntime.h"
#include "Network/FServerSession.h"
#include "Engine/Engine.h"
#include "Engine/APlayerController.h"
#include "Engine/Audio/FAudioSystem.h"
#include "Engine/FProject.h"
#include "Engine/UWorld.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/UWorldSettings.h"
#include "Engine/WorldPartition/FCellSerializer.h"
#include "WorldPartition/FWorldPartitionBuilder.h"
#include "Engine/AGameMode.h"
#include "Engine/ULevel.h"
#include "Engine/AActor.h"
#include "Engine/Component/UActorComponent.h"
#include "Engine/Component/UCameraComponent.h"
#include "CoreUObject/FObjectDuplicationContext.h"
#include "CoreUObject/Reflection/Cast.h"
#include "RenderCore/IRendererModule.h"
#include <algorithm>
#include <cmath>
#include <format>

using namespace Core::Literals;

namespace Editor {

    struct FPlayInEditorSession::FPlayMenuState {
        Game::FGameMenu mMenu{};
        Game::FGameSettings mSettings{};
        Game::FGameDisplayPreview mDisplayPreview{};
        Engine::FWidgetDrawList mOverlay{};
        std::filesystem::path mSettingsPath{};
        FVector mPreviousAudioMix{};
        float mFrameSeconds{};
        bool mSettingsDirty{};
        bool mPausedWorld{};
        bool mResumeCapture{};
    };

    constinit const Core::FTime Editor::FPlayInEditorSession::mDefaultStep{1.0f / 60_Hz};

    /**
     * @brief 전달받은 설정과 의존성으로 FPlayInEditorSession의 초기 상태를 구성합니다.
     */
    Editor::FPlayInEditorSession::FPlayInEditorSession(Engine::UEngine* Engine, Editor::FEditorContext* Context, Editor::FEditorViewport* Viewport)
		: mMultiplayerSession{std::make_unique<Editor::FMultiplayerPlaySession>()},
		  mEngine{Engine},
		  mContext{Context},
		  mViewport{Viewport},
		  mInspectionContext{Engine},
		  mGameClient{Engine} {
    }

    /**
     * @brief 객체의 수명을 끝내고 소유한 자원을 정리합니다.
     */
    Editor::FPlayInEditorSession::~FPlayInEditorSession() {
        Stop(true);
    }

    const FPlayInEditorSession::FOptions& FPlayInEditorSession::GetOptions() const {
        return mOptions;
    }

    bool FPlayInEditorSession::SetOptions(const FOptions& Options) {
        const bool MissingDedicatedClient{Options.mMultiplayer && !Options.mListenServer && Options.mClientCount == 0};
        const bool InvalidRoomMode{Options.mRoomServer && (!Options.mMultiplayer || Options.mConnectToServer || Options.mListenServer)};
        const bool InvalidRemoteOptions{Options.mRemoteServerPort == 0 || Options.mRemoteServerPort > 65535 || Options.mRemoteClientCount == 0 || Options.mRemoteClientCount > Editor::MaxMultiplayerPlayClients};
        const bool InvalidViewportResolution{Options.mViewportResolution > EViewportResolution::ScreenPercentage || Options.mViewportWidth < 320 || Options.mViewportWidth > 7680 || Options.mViewportHeight < 180 || Options.mViewportHeight > 4320 || Options.mScreenPercentage < 25 || Options.mScreenPercentage > 200};
        if (IsActive() || IsMultiplayerActive() || Options.mWindowWidth < 320 || Options.mWindowWidth > 7680 || Options.mWindowHeight < 180 || Options.mWindowHeight > 4320 || MissingDedicatedClient || Options.mClientCount > Editor::MaxMultiplayerPlayClients || InvalidRemoteOptions || InvalidRoomMode || InvalidViewportResolution) {
            return false;
        }

        mOptions = Options;

        return true;
    }

    void FPlayInEditorSession::SetWindowResolutionChangedHandler(std::function<void()> Handler) {
        mWindowResolutionChanged = std::move(Handler);
    }

    bool FPlayInEditorSession::IsPlayingInNewWindow() const {
        return IsActive() && mPlayWindow != nullptr;
    }

    void FPlayInEditorSession::DrawPlayWindow() {
        if (mPlayWindow != nullptr && mPlayMenu != nullptr && !mPlayWindow->Draw(*mViewport->GetStatistics(), mPlayMenu->mOverlay, mPlayMenu->mSettings.mVSync != 0)) {
            mContext->AddLog("PIE window could not present its frame");
            mStopRequested = true;
        }
    }

    void FPlayInEditorSession::DrawPlayMenuOverlay() {
        if (mPlayWindow != nullptr || mPlayMenu == nullptr || mPlayMenu->mOverlay.IsEmpty()) {
            return;
        }
        const FVector2 Size{mViewport->GetPlayRenderSize()};
        if (Size.x > 0.0f && Size.y > 0.0f) {
            mEngine->GetRenderer()->RenderViewportUI(mViewport->GetRenderTarget(), mPlayMenu->mOverlay, Size);
        }
    }

    void Editor::FPlayInEditorSession::AttachPlayViewport() {
        const EViewportResolution Resolution{mOptions.mViewportResolution};
        const FVector2 FixedSize{Resolution == EViewportResolution::Fixed ? FVector2{static_cast<float>(mOptions.mViewportWidth), static_cast<float>(mOptions.mViewportHeight)} : FVector2{}};
        const Uint32 ScreenPercentage{Resolution == EViewportResolution::ScreenPercentage ? mOptions.mScreenPercentage : 100u};
        mViewport->SetPlayClient(&mGameClient, FixedSize, ScreenPercentage);
    }

    /**
     * @brief 편집 월드와 뷰포트 상태가 PIE 시작 조건을 만족하는지 검사합니다.
     */
    bool Editor::FPlayInEditorSession::CanStart(EMode Mode) const {
		if (mEngine == nullptr || mContext == nullptr || IsActive() || IsMultiplayerActive() || mEngine->IsDispatching() || mContext->IsChangingState()) {
			return false;
		}

		if (Mode == EMode::Play && mOptions.mConnectToServer) {
			return mContext->GetProject() != nullptr;
		}

		if (Mode == EMode::Play && mOptions.mRoomServer) {
			const auto* Project{mContext->GetProject()};
			return Project != nullptr && !Project->GetMultiplayerLobbyScene().empty();
		}

		if (mViewport == nullptr || mContext->IsSceneEditActive() || !mContext->CanEditWorld() || mContext->GetWorld()->GetPersistentLevel() == nullptr || mViewport->GetClient()->GetGizmo().IsDragging()) {
			return false;
		}

		if (Mode == EMode::Play && mOptions.mMultiplayer) {
			return mContext->GetProject() != nullptr;
		}

		if (Mode == EMode::Simulate || mContext->GetWorld()->GetActiveCamera() != nullptr) {
			return true;
		}

		// 게임 모드 스폰으로 플레이어 카메라가 생성될 수 있는 씬은 BeginPlay 이후 카메라 검사를 진행
		if (const Engine::UWorldSettings* Settings{mContext->GetWorld()->GetWorldSettings()}; Settings != nullptr && !Settings->GetGameModeOverride().empty()) {
			return true;
		}

		if (const Engine::FProject* Project{mEngine->GetProject()}; Project != nullptr && !Project->GetDefaultGameMode().empty()) {
			return true;
		}

		for (const auto& Actor : mContext->GetWorld()->GetPersistentLevel()->GetActors()) {
			if (!Actor->IsPendingDestroy() && CoreUObject::Cast<Engine::AGameMode>(Actor.get()) != nullptr) {
				return true;
			}
		}

		return false;
    }

    /**
     * @brief 편집 월드를 복제하여 PIE를 시작하고 뷰포트 입력과 조회 대상을 연결합니다.
     */
    bool Editor::FPlayInEditorSession::Start(Core::FInput* Input, EMode Mode) {
        if (Mode == EMode::Play && mOptions.mConnectToServer) {
            return CanStart(Mode) && StartRemoteMultiplayer();
        }

        if (Mode == EMode::Play && mOptions.mMultiplayer && !mOptions.mListenServer) {
            return CanStart(Mode) && StartMultiplayer();
        }

        const bool Playing{Mode == EMode::Play};

        if (!CanStart(Mode)) {
            if (Playing && !IsActive() && mContext != nullptr && mContext->GetWorld() != nullptr && mContext->GetWorld()->GetActiveCamera() == nullptr) {
                mContext->AddLog("PIE requires an active world camera");
            }

            return false;
        }

        const bool Listening{Playing && mOptions.mMultiplayer && mOptions.mListenServer};
        Core::FString Error{};
        const Core::FString Scene{Listening ? GetSavedMultiplayerScene(Error) : Core::FString{}};
        if (Listening && Scene.empty()) {
            mContext->AddLog(Error);
            return false;
        }

        mContext->RestorePreview();

        mMode = Mode;
        mTransitioning = true;
        mStopRequested = false;
        mContext->mPlayLocked = true;
        mPreviousWorld = mEngine->GetWorldHandle();

        const Editor::FEditorViewportClient* ViewportClient{mViewport->GetClient()};
        mGameClient.SetDepthOfFieldShowFlag(ViewportClient->GetShowFlags().mDepthOfField);
        mGameClient.SetMovementPathsShowFlag(ViewportClient->GetShowFlags().mMovementPaths, ViewportClient->GetLineThickness());
        mGameClient.SetPhysicsBodiesView(ViewportClient->GetViewMode() == Engine::EViewMode::PhysicsBodies, ViewportClient->GetLineThickness());
		mGameClient.SetWorldPartitionCellsView(ViewportClient->GetViewMode() == Engine::EViewMode::WorldPartitionCells);

        Engine::UWorld* Source{mContext->GetWorld()};
        CoreUObject::FObjectDuplicationContext Duplication{};
        Core::TArray<std::pair<const CoreUObject::UObject*, CoreUObject::TObjectRef<CoreUObject::UObject>>> Originals{};

		const bool PartitionEnabled{Source->GetWorldSettings() != nullptr && Source->GetWorldSettings()->IsWorldPartitionEnabled()};

		if (Listening) {
            Game::RegisterRuntimeTypes();
            auto Context{Game::LoadRuntimeWorldContext(*mContext->GetProject(), Scene, Engine::EWorldType::PIE, Engine::ENetMode::ListenServer, Error)};
            if (Context != nullptr) {
                mPlayWorld = mEngine->RegisterWorld(std::move(Context));
            }
		} else if (PartitionEnabled) {
			// 파티션 활성 씬은 전체 에디터 월드를 복제하지 않고 빌드된 영속 씬과 Manifest로 시작
			const Engine::EWorldPartitionBuildStatus BuildStatus{Editor::FWorldPartitionBuilder::EvaluateBuildStatus(*mContext)};

			if (BuildStatus != Engine::EWorldPartitionBuildStatus::Ready) {
				mContext->AddLog(BuildStatus == Engine::EWorldPartitionBuildStatus::Dirty
					? "World Partition build is dirty. Save the scene and run Build World Partition before PIE."
					: "World Partition is not built. Save the scene and run Build World Partition before PIE.");
				mTransitioning = false;
				mContext->mPlayLocked = false;

				return false;
			}

			std::unique_ptr<Engine::FWorldContext> PartitionContext{};
			bool HandledPartition{};

			if (!Engine::FCellSerializer::TryLoadPartitionedScene(mContext->GetScenePath(), Source->GetAssets(), Engine::EWorldType::PIE, true, PartitionContext, HandledPartition, Error)) {
				mContext->AddLog("Cannot start World Partition PIE: " + (Error.empty() ? Core::FString{"Unknown error"} : Error));
				mTransitioning = false;
				mContext->mPlayLocked = false;

				return false;
			}

			mPlayWorld = mEngine->RegisterWorld(std::move(PartitionContext));
		} else {
			Originals = {{Source, CoreUObject::MakeObjectRef(Source)}, {Source->GetPersistentLevel(), CoreUObject::MakeObjectRef(Source->GetPersistentLevel())}};

			for (CoreUObject::TObjectRef<CoreUObject::UObject> Handle : mContext->GetActorRefs()) {
				const Engine::AActor* Actor{CoreUObject::Cast<Engine::AActor>(mContext->ResolveObject(Handle))};

				Originals.push_back({Actor, Handle});

				for (const auto& Component : Actor->GetComponents()) {
					Originals.push_back({Component.get(), CoreUObject::MakeObjectRef(Component)});
				}
			}

			mPlayWorld = mEngine->DuplicateWorld(mContext->GetWorldHandle(), Engine::EWorldType::PIE, Error, &Duplication);
		}

        Engine::UWorld* World{mEngine->GetWorld(mPlayWorld)};
        bool Ready{World != nullptr && !mStopRequested && mInspectionContext.SetWorld(mPlayWorld) && (!Playing || mGameClient.SetWorld(mPlayWorld))};

        if (Ready) {
            for (const auto& [Original, Handle] : Originals) {
                CoreUObject::UObject* Duplicate{Duplication.FindDuplicate(Original)};

                if (Duplicate != nullptr && mContext->ResolveObject(Handle) == Original) {
                    mObjectPairs.push_back({Handle, CoreUObject::MakeObjectRef(Duplicate)});
                }
            }

            Core::TArray<CoreUObject::TObjectRef<Engine::AActor>> Selection{};

            for (CoreUObject::TObjectRef<CoreUObject::UObject> Handle : mContext->GetSelectedActors()) {
                const CoreUObject::TObjectRef<CoreUObject::UObject> Copy{FindPlayObject(Handle)};

                if (Copy.IsValid()) {
                    Selection.push_back(CoreUObject::Cast<Engine::AActor>(Copy.Get()));
                }
            }

            mInspectionContext.SetSelectedActors(Selection);

            if (Playing && !Listening && mOptions.mStartAtEditorCamera) {
                Engine::UCameraComponent* Camera{World->GetActiveCamera()};
                const Engine::FEditorCameraState EditorCamera{ViewportClient->GetPerspectiveCamera()};

                Ready = Camera != nullptr && Camera->SetTransform(FTransform{EditorCamera.GetLocation(), FQuat{EditorCamera.GetRotation()}, {1.0f, 1.0f, 1.0f}}) && Camera->SetFieldOfView(EditorCamera.GetFieldOfView());
            }

            if (Ready && Playing && !Listening && mOptions.mNewWindow) {
                mPlayWindow = std::make_unique<Editor::FPlayInEditorWindow>();
                Ready = mPlayWindow->Initialize(mEngine->GetRenderer(), &mGameClient, mOptions.mWindowWidth, mOptions.mWindowHeight, mOptions.mCaptureInput && !mOptions.mStartPaused);

                if (Ready) {
                    Input = &mPlayWindow->GetInput();
                }
            }

            if (CoreUObject::UObject * Selected{mContext->GetSelectedObject()}) {
                const CoreUObject::TObjectRef<CoreUObject::UObject> Copy{FindPlayObject(CoreUObject::MakeObjectRef(Selected))};

                if (Selection.size() <= 1 && Copy.IsValid()) {
                    mInspectionContext.SelectObject(Copy);
                }
            }

            Ready = Ready && mEngine->SetCurrentWorld(mPlayWorld) && World->BeginPlay() && World->GetPlayState() == Engine::EWorldPlayState::Playing && (!Playing || World->GetActiveCamera() != nullptr) && !mStopRequested;

            if (Ready && Listening) {
                Ready = StartListenServer(Scene, Error);
            } else if (Ready && mOptions.mStartPaused) {
                Ready = World->SetPaused(true);
            }
        }

        if (Ready) {
            mInput = Input;

            if (mInput != nullptr) {
                mInput->SetGameInputEnabled(false);
            }

            if (Playing && mPlayWindow == nullptr) {
                AttachPlayViewport();

                if (mOptions.mCaptureInput && (Listening || !mOptions.mStartPaused)) {
                    mViewport->CapturePlayInput();
                }
            }

            if (Playing) {
                InitializePlayMenu();
            }
        }

        mTransitioning = false;

        if (Ready) {
            mContext->AddLog(Listening ? "Listen Server PIE started" : Playing ? "PIE started" : "Simulation started");
        } else {
            mContext->AddLog(Error.empty() ? (Playing ? "PIE could not start" : "Simulation could not start") : Error);

            if (mPlayWorld.IsValid()) {
                Stop();
            } else {
                mMode = EMode::Play;
                mContext->mPlayLocked = false;
                mPreviousWorld = {};
                mStopRequested = false;
            }
        }

        return Ready;
    }

    /**
     * @brief PIE 실행을 종료하고 복제 월드와 객체 대응표를 정리한 뒤 편집 상태를 복원합니다.
     */
    bool Editor::FPlayInEditorSession::Stop(bool WaitForMultiplayer) {
        if (!IsActive() && IsMultiplayerActive()) {
            mMultiplayerSession->Stop(WaitForMultiplayer);
            SetInspectingServer(false);
            return true;
        }

        if (!IsActive()) {
            return false;
        }

        if (mTransitioning || mEngine->IsDispatching()) {
            mStopRequested = true;

            return true;
        }

        mTransitioning = true;

        if (mListenServer != nullptr) {
            mMultiplayerSession->Stop(true);
            mListenServer.reset();
            SetInspectingServer(false);
        }

        if (mPlayMenu != nullptr) {
            ClosePlayMenu(false);
            SavePlayMenuSettings();
            const FVector Mix{mPlayMenu->mPreviousAudioMix};
            Engine::FAudioSystem::Get().SetMixVolumes(Mix.x, Mix.y, Mix.z);
            mGameClient.SetRenderOverrides(std::nullopt);
            mPlayMenu.reset();
        }

        if (mInput != nullptr) {
            mInput->SetGameMouseScale({1.0f, 1.0f});
            mInput->SetGameInputEnabled(false);
            mInput = nullptr;
        }

        const bool Simulating{IsSimulating()};

		// Eject나 Possess를 거친 세션도 항상 플레이 클라이언트 연결을 정리
		mViewport->ReleasePlayInput();
		mViewport->SetPlayClient(nullptr);
		mGameClient.SetWorld({});

        mInspectionContext.Reset();

        if (mEngine->GetWorld(mPlayWorld) != nullptr) {
            mEngine->DestroyWorld(mPlayWorld);
        }

        mPlayWindow.reset();

        const Engine::FWorldHandle Restore{mEngine->GetWorld(mPreviousWorld) != nullptr ? mPreviousWorld : mContext->GetWorldHandle()};

        if (mEngine->GetWorld(Restore) != nullptr) {
            mEngine->SetCurrentWorld(Restore);
        }

        mObjectPairs.clear();
        mPlayWorld = {};
        mPreviousWorld = {};
        mMode = EMode::Play;
        mContext->mPlayLocked = false;
        mStopRequested = false;
        mTransitioning = false;
        mContext->AddLog(Simulating ? "Simulation stopped" : "PIE stopped");

        return true;
    }

    /**
     * @brief PIE 월드의 실행을 일시정지하거나 재개합니다.
     */
    bool Editor::FPlayInEditorSession::SetPaused(bool Paused) {
        Engine::UWorld* World{mEngine->GetWorld(mPlayWorld)};

        return !IsListenServerActive() && !mTransitioning && !mEngine->IsDispatching() && World != nullptr && World->SetPaused(Paused);
    }

    /**
     * @brief 일시정지한 PIE 월드를 지정한 시간만큼 한 번 갱신합니다.
     */
    bool Editor::FPlayInEditorSession::Step(Core::FTime DeltaTime) {
        Engine::UWorld* World{mEngine->GetWorld(mPlayWorld)};

        return !IsListenServerActive() && !mTransitioning && !mEngine->IsDispatching() && World != nullptr && DeltaTime.IsFinite() && DeltaTime > Core::FTime{} && World->Step(DeltaTime);
    }

    /**
     * @brief PIE 월드의 유효성을 검사하고 지연된 종료 요청을 처리합니다.
     */
    void Editor::FPlayInEditorSession::Update() {
        if (IsMultiplayerActive()) {
            UpdateMultiplayer();
        }

        if (!IsActive() || mTransitioning || mEngine->IsDispatching()) {
            return;
        }

        const Engine::UWorld* World{mEngine->GetWorld(mPlayWorld)};
		const Engine::FWorldContext* Context{mEngine->GetWorldContext(mPlayWorld)};
		const bool LoadingScene{Context != nullptr && Context->IsLoadingScene()};
        const bool Playing{mMode == EMode::Play};
        const bool CameraMissing{Playing && !LoadingScene && World != nullptr && World->GetActiveCamera() == nullptr};
		const bool WorldStopped{!LoadingScene && (World == nullptr || World->GetPlayState() == Engine::EWorldPlayState::Stopped)};

        if (mStopRequested || WorldStopped || CameraMissing || (mPlayWindow != nullptr && !mPlayWindow->IsOpen())) {
            if (CameraMissing) {
                mContext->AddLog("PIE stopped because its active camera was removed");
            }

            Stop();

            return;
        }

        if (Playing) {
            const Editor::FEditorViewportClient* ViewportClient{mViewport->GetClient()};
            mGameClient.SetMovementPathsShowFlag(ViewportClient->GetShowFlags().mMovementPaths, ViewportClient->GetLineThickness());
            mGameClient.SetPhysicsBodiesView(ViewportClient->GetViewMode() == Engine::EViewMode::PhysicsBodies, ViewportClient->GetLineThickness());
			mGameClient.SetWorldPartitionCellsView(ViewportClient->GetViewMode() == Engine::EViewMode::WorldPartitionCells);
        }

        if (mPlayMenu != nullptr && mPlayMenu->mPausedWorld) {
            return;
        }

        Engine::FWorldHandle Replacement{};
        Core::FString Error{};
        bool Ready{true};

        mTransitioning = true;

        const bool Changed{mEngine->ProcessSceneTransition(mPlayWorld, Replacement, Error, Playing || IsListenServerActive())};

        if (Changed) {
            mPlayWorld = Replacement;
            mObjectPairs.clear();
            mInspectionContext.Reset();

			const Engine::FWorldContext* UpdatedContext{mEngine->GetWorldContext(mPlayWorld)};
			const bool StillLoading{UpdatedContext != nullptr && UpdatedContext->IsLoadingScene()};
			// 로딩 공백 동안에는 월드가 비어 있으므로 검사 컨텍스트 연결을 로딩 완료 시점까지 보류
			const bool InspectionReady{StillLoading || mInspectionContext.SetWorld(mPlayWorld)};
			const bool ClientReady{!Playing || mGameClient.SetWorld(mPlayWorld)};
            Ready = InspectionReady && ClientReady;

            if (!Ready && Error.empty()) {
                Error = "Cannot connect the new PIE scene";
            }
        }

        mTransitioning = false;

        if (!Error.empty()) {
            mContext->AddLog("Scene transition failed: " + Error);
        }

        if (Changed && (!Ready || (!Error.empty() && mEngine->GetWorld(mPlayWorld) == nullptr) || mStopRequested)) {
            Stop();
        }
    }

    void Editor::FPlayInEditorSession::UpdateMultiplayer() {
        if (IsMultiplayerActive()) {
            mMultiplayerSession->Update(*mContext);
            if (!IsMultiplayerActive()) {
                SetInspectingServer(false);
                if (IsListenServerActive()) {
                    Stop();
                }
            }
        }
    }

    void Editor::FPlayInEditorSession::TickListenServer(bool AfterWorldTick, float DeltaTime) {
        if (!IsListenServerActive()) {
            return;
        }

        const auto* Context{mEngine->GetWorldContext(mPlayWorld)};
        if (Context == nullptr || Context->GetWorld() == nullptr || Context->IsLoadingScene()) {
            return;
        }

        Core::FString Error{};
        if (AfterWorldTick ? !mListenServer->ReplicatePawns(Error) : !mListenServer->Tick(DeltaTime, Error)) {
            mContext->AddLog(Error);
            Stop();
        } else if (AfterWorldTick) {
            mMultiplayerSession->PublishServerWorld(*Context->GetWorld(), Context->GetTransitionState().mCurrentScenePath);
        }
    }

    /**
     * @brief PIE 게임 뷰포트에 프레임 입력과 경과 시간을 전달합니다.
     */
    void Editor::FPlayInEditorSession::ProcessInput(float DeltaTime, bool AllowInput) {
        if (mInput == nullptr) {
            return;
        }

        if (HandlePlayMenuInput(DeltaTime, AllowInput)) {
            mInput->SetGameInputEnabled(false);
            return;
        }

        const Engine::UWorld* World{mEngine->GetWorld(mPlayWorld)};
        const bool Playing{!IsSimulating() && World != nullptr && World->GetPlayState() == Engine::EWorldPlayState::Playing && !mStopRequested};

        if (!Playing) {
            if (mPlayWindow != nullptr) {
                mPlayWindow->ReleaseInput();
            } else {
                mViewport->ReleasePlayInput();
            }
        }

        const bool Captured{Playing && (mPlayWindow != nullptr ? mPlayWindow->IsInputCaptured() : mViewport->IsPlayInputCaptured())};

        mInput->SetGameInputEnabled(Playing && (mPlayWindow != nullptr || AllowInput) && Captured);

        if (Playing && mPlayWindow != nullptr) {
            mGameClient.ProcessInput(*mInput, DeltaTime);
        } else if (Playing) {
            Core::FInput ViewportInput{*mInput};
            ViewportInput.SetMousePosition(mViewport->GetPlayMousePosition(), false);
            mGameClient.ProcessInput(ViewportInput, DeltaTime, mViewport->GetPlayRenderSize());
        }
    }

    void FPlayInEditorSession::InitializePlayMenu() {
        mPlayMenu = std::make_unique<FPlayMenuState>();
        mPlayMenu->mPreviousAudioMix = Engine::FAudioSystem::Get().GetMixVolumes();
        mPlayMenu->mSettings.mVSync = 0;
        mPlayMenu->mSettings.mDepthOfField = mViewport->GetClient()->GetShowFlags().mDepthOfField ? 1 : 0;
        if (const auto* Project{mContext->GetProject()}) {
            mPlayMenu->mSettingsPath = Project->GetRootPath() / "Saved/PIEGameSettings.ini";
            mPlayMenu->mSettings.Load(mPlayMenu->mSettingsPath);
        }
        ApplyPlayMenuSettings();
    }

    void FPlayInEditorSession::ApplyPlayMenuSettings() {
        const auto& Settings{mPlayMenu->mSettings};
        Settings.ApplyToViewport(mGameClient);
        Settings.ApplyAudio();
        if (mInput != nullptr) {
            Settings.ApplyToInput(*mInput);
        }
        const auto Shadows{Settings.GetShadows(mEngine->GetRenderer()->GetShadowSettings())};
        mGameClient.SetRenderOverrides(Engine::FGameViewportClient::FRenderOverrides{Shadows, Settings.mMeshLod != 0, Settings.mOcclusionCulling != 0, Settings.mDepthPrepass != 0, Settings.mSkinCache != 0});
    }

    void FPlayInEditorSession::SavePlayMenuSettings() {
        if (mPlayMenu->mSettingsDirty && !mPlayMenu->mSettingsPath.empty()) {
            Core::FString Error{};
            mPlayMenu->mSettingsDirty = !mPlayMenu->mSettings.Save(mPlayMenu->mSettingsPath, Error);
            if (mPlayMenu->mSettingsDirty) {
                mContext->AddLog("Cannot save PIE game settings: " + Error);
            }
        }
    }

    bool FPlayInEditorSession::HandlePlayMenuInput(float DeltaTime, bool AllowInput) {
        if (mPlayMenu == nullptr || IsSimulating()) {
            return false;
        }
        using EAction = Game::FGameMenu::EAction;
        using ESurface = Game::FGameMenu::ESurface;

        auto& State{*mPlayMenu};
        State.mOverlay.Clear();
        if (State.mDisplayPreview.IsExpired()) {
            RevertPlayDisplay();
        }
        const bool Focused{mInput->IsFocused() && (mPlayWindow != nullptr || AllowInput)};
        FVector2 Size{mPlayWindow != nullptr ? mPlayWindow->GetSize() : mViewport->GetPlayRenderSize()};
        const bool Visible{Size.x > 0.0f && Size.y > 0.0f};
        bool Toggle{Focused && Visible && mInput->WasPressed(Core::EKey::Escape)};
        if (Focused && Visible) {
            for (Index_t Pad{}; Pad < Core::FInput::MaxGamepads; ++Pad) {
                Toggle |= mInput->WasGamepadButtonPressed(Pad, Core::EGamepadButton::Start) || (State.mMenu.IsOpen() && mInput->WasGamepadButtonPressed(Pad, Core::EGamepadButton::East));
            }
        }

        const bool WasOpen{State.mMenu.IsOpen()};
        if (Toggle && WasOpen) {
            if (State.mDisplayPreview.IsActive()) {
                RevertPlayDisplay();
                Size = mPlayWindow->GetSize();
            } else if (State.mMenu.Back()) {
                ClosePlayMenu(true);
            }
        } else if (Toggle) {
            auto* Context{mEngine->GetWorldContext(mPlayWorld)};
            auto* World{Context != nullptr && !Context->IsLoadingScene() ? Context->GetWorld() : nullptr};
            if (World != nullptr && !mStopRequested) {
                State.mMenu.Open(true, {0, Game::FindGameResolutionIndex(Size)}, mPlayWindow != nullptr ? ESurface::EditorWindow : ESurface::EditorViewport);
                State.mPausedWorld = !IsListenServerActive() && World->GetPlayState() == Engine::EWorldPlayState::Playing && World->SetPaused(true);
                State.mResumeCapture = mPlayWindow != nullptr ? mPlayWindow->IsInputCaptured() : mViewport->IsPlayInputCaptured();
                if (mPlayWindow != nullptr) {
                    mPlayWindow->SetMenuOpen(true);
                } else {
                    mViewport->SetPlayMenuOpen(true);
                }
            }
        }

        if (State.mMenu.IsOpen() && Visible) {
            const Core::FInput Unfocused{};
            const FVector2 Mouse{mPlayWindow != nullptr ? mPlayWindow->GetMenuMousePosition() : mViewport->GetPlayMousePosition()};
            const auto Previous{State.mSettings};
            const HWND Window{mPlayWindow != nullptr ? mPlayWindow->GetWindowHandle() : nullptr};
            const EAction Action{State.mMenu.Draw(State.mOverlay, Size, Mouse, Focused ? *mInput : Unfocused, DeltaTime, State.mSettings, IsListenServerActive(), false, State.mDisplayPreview.GetRemainingSeconds(), Window)};
            if (State.mSettings != Previous) {
                ApplyPlayMenuSettings();
                State.mSettingsDirty = true;
            }
            if (Action == EAction::Close) {
                ClosePlayMenu(true);
            } else if (Action == EAction::Quit) {
                mStopRequested = true;
            } else if (Action == EAction::PreviewDisplay && mPlayWindow != nullptr) {
                Core::FString Error{};
                if (State.mDisplayPreview.Begin(Window, State.mMenu.GetDisplayDraft(), Error)) {
                    State.mMenu.SetStatus({});
                    State.mOverlay.Clear();
                    Size = mPlayWindow->GetSize();
                } else {
                    State.mMenu.ResetDisplayDraft({0, Game::FindGameResolutionIndex(mPlayWindow->GetSize())});
                    State.mMenu.SetStatus(std::move(Error));
                }
            } else if (Action == EAction::KeepDisplay) {
                State.mDisplayPreview.Keep();
                const Game::FGameResolution Resolution{Game::GetGameResolution(State.mMenu.GetDisplayDraft().mResolution)};
                mOptions.mWindowWidth = Resolution.mWidth;
                mOptions.mWindowHeight = Resolution.mHeight;
                if (mWindowResolutionChanged) {
                    mWindowResolutionChanged();
                }
            } else if (Action == EAction::RevertDisplay) {
                RevertPlayDisplay();
                State.mOverlay.Clear();
                Size = mPlayWindow->GetSize();
            }
        }

        if (Visible && State.mSettings.mShowFps && DeltaTime > 0.0f) {
            State.mFrameSeconds = State.mFrameSeconds > 0.0f ? std::lerp(State.mFrameSeconds, DeltaTime, std::clamp(DeltaTime * 6.0f, 0.0f, 1.0f)) : DeltaTime;
            const Engine::FWidgetRect Bounds{Size.x - 139.0f, 9.0f, 130.0f, 31.0f};
            State.mOverlay.AddSolidRect(Bounds, {0.04f, 0.035f, 0.035f, 0.86f}, 14);
            State.mOverlay.AddText(Bounds, std::format("{:.0f} FPS", 1.0f / State.mFrameSeconds), 18.0f, {1.0f, 0.9f, 0.76f, 1.0f}, Engine::EWidgetHorizontalAlignment::Center, Engine::EWidgetVerticalAlignment::Center, 15);
        } else {
            State.mFrameSeconds = 0.0f;
        }

        return WasOpen || Toggle || State.mMenu.IsOpen();
    }

    void FPlayInEditorSession::RevertPlayDisplay() {
        mPlayMenu->mDisplayPreview.Revert(mPlayWindow->GetWindowHandle());
        mPlayMenu->mMenu.ResetDisplayDraft({0, Game::FindGameResolutionIndex(mPlayWindow->GetSize())});
    }

    void FPlayInEditorSession::ClosePlayMenu(bool ResumeCapture) {
        auto& State{*mPlayMenu};
        if (!State.mMenu.IsOpen()) {
            return;
        }

        if (State.mDisplayPreview.IsActive()) {
            RevertPlayDisplay();
        }
        State.mMenu.Close();
        State.mOverlay.Clear();
        if (State.mPausedWorld) {
            if (auto* World{mEngine->GetWorld(mPlayWorld)}) {
                World->SetPaused(false);
            }
            State.mPausedWorld = false;
        }

        if (mPlayWindow != nullptr) {
            mPlayWindow->SetMenuOpen(false);
            if (ResumeCapture && State.mResumeCapture) {
                mPlayWindow->CaptureInput();
            }
        } else {
            mViewport->SetPlayMenuOpen(false);
            if (ResumeCapture && State.mResumeCapture) {
                mViewport->CapturePlayInput();
            }
        }
        State.mResumeCapture = false;
        SavePlayMenuSettings();
    }

    /**
     * @brief PIE 월드가 엔진에 유효하게 등록되어 실행 세션이 활성인지 검사합니다.
     */
    bool Editor::FPlayInEditorSession::IsActive() const {
        return mTransitioning || mPlayWorld.IsValid();
    }

    bool Editor::FPlayInEditorSession::IsMultiplayerActive() const {
        return mMultiplayerSession->IsActive();
    }

    bool Editor::FPlayInEditorSession::IsListenServerActive() const {
        return mListenServer != nullptr;
    }

    Core::FString Editor::FPlayInEditorSession::GetMultiplayerStatus() const {
        return mMultiplayerSession->GetStatus();
    }

    bool Editor::FPlayInEditorSession::CanInspectServer() const {
        return IsMultiplayerActive() && !mOptions.mConnectToServer && !mOptions.mRoomServer;
    }

    void Editor::FPlayInEditorSession::SetInspectingServer(bool Inspect) {
        mInspectServer = Inspect && CanInspectServer();
        if (!mInspectServer) {
            mSelectedServerActor = Core::FGuid::Null();
        }
    }

    bool Editor::FPlayInEditorSession::IsInspectingServer() const {
        return CanInspectServer() && mInspectServer;
    }

    void Editor::FPlayInEditorSession::SelectServerActor(const Core::FGuid& ActorId) {
        mSelectedServerActor = ActorId;
    }

    const Core::FEditorPlayChannel::FActorState* Editor::FPlayInEditorSession::GetSelectedServerActor() const {
        if (!mSelectedServerActor.IsValid()) {
            return nullptr;
        }
        const auto& Actors{GetServerWorld().mActors};
        const auto Selected{std::ranges::find(Actors, mSelectedServerActor, &Core::FEditorPlayChannel::FActorState::mId)};
        return Selected != Actors.end() ? &*Selected : nullptr;
    }

    const Core::FEditorPlayChannel::FWorldSnapshot& Editor::FPlayInEditorSession::GetServerWorld() const {
        return mMultiplayerSession->GetServerWorld();
    }

    const Core::FEditorPlayChannel::FWorldSnapshot* Editor::FPlayInEditorSession::GetServerDebugSnapshot() const {
        const auto& Snapshot{GetServerWorld()};
        if (!IsMultiplayerActive() || !mOptions.mServerDebugDrawing || Snapshot.mLines.empty()) {
            return nullptr;
        }
        if (IsListenServerActive()) {
            const auto* Context{mEngine->GetWorldContext(mPlayWorld)};
            return Context != nullptr && Context->GetTransitionState().mCurrentScenePath == Snapshot.mScene.data() ? &Snapshot : nullptr;
        }
        return mContext->GetScenePath() == mDedicatedEditorScenePath && mDedicatedScene == Snapshot.mScene.data() ? &Snapshot : nullptr;
    }

    void Editor::FPlayInEditorSession::SetServerDebugDrawing(bool Enabled) {
        mOptions.mServerDebugDrawing = Enabled;
        mMultiplayerSession->SetDebugDrawing(Enabled);
    }

    bool Editor::FPlayInEditorSession::StartMultiplayer() {
        Core::FString Error{};
        const Engine::FProject& Project{*mContext->GetProject()};
        if (mOptions.mRoomServer) {
            const auto Scene{Project.ResolveMultiplayerScene({})};
            if (!mMultiplayerSession->Start(Project.GetFilePath(), Scene, mOptions.mClientCount, false, 0, Error, true)) {
                mContext->AddLog(Error);
                return false;
            }
            return true;
        }
        const auto Scene{GetSavedMultiplayerScene(Error)};
        const auto ScenePath{Scene.empty() ? std::filesystem::path{} : Project.GetAssets()->ResolvePath(Core::FilePath::FromUtf8(Scene), Error)};
        if (ScenePath.empty() || !mMultiplayerSession->Start(Project.GetFilePath(), Scene, mOptions.mClientCount, mOptions.mServerDebugDrawing, 0, Error)) {
            mContext->AddLog(Error);
            return false;
        }
        mDedicatedEditorScenePath = ScenePath;
        mDedicatedScene = Scene;
        return true;
    }

    bool Editor::FPlayInEditorSession::StartRemoteMultiplayer() {
        const auto& Project{*mContext->GetProject()};
        Core::FString Error{};
        if (!mMultiplayerSession->StartRemote(Project.GetFilePath(), mOptions.mRemoteServerAddress, static_cast<std::uint16_t>(mOptions.mRemoteServerPort), mOptions.mRemoteClientCount, Error)) {
            mContext->AddLog(Error);
            return false;
        }

        mContext->AddLog(std::format("Launched {} client(s) for {}:{}.", mOptions.mRemoteClientCount, mOptions.mRemoteServerAddress, mOptions.mRemoteServerPort));
        return true;
    }

    Core::FString Editor::FPlayInEditorSession::GetSavedMultiplayerScene(Core::FString& Error) const {
        const auto& ScenePath{mContext->GetScenePath()};
        std::error_code Code{};
        if (ScenePath.empty() || !std::filesystem::is_regular_file(ScenePath, Code)) {
            Error = "Save the current level before starting multiplayer play.";
            return {};
        }

        const Engine::FProject& Project{*mContext->GetProject()};
        if (mContext->HasUnsavedSceneEdits()) {
            mContext->AddLog("Multiplayer play is using the last saved version of this level.");
        }
        const auto RelativePath{Project.GetAssets()->GetRelativePath(ScenePath, Error)};
        return RelativePath.empty() ? Core::FString{} : Project.ResolveMultiplayerScene(RelativePath);
    }

    bool Editor::FPlayInEditorSession::StartListenServer(const Core::FString& Scene, Core::FString& Error) {
        const auto* Controller{mEngine->GetWorld(mPlayWorld)->GetFirstPlayerController()};
        if (Controller == nullptr || Controller->GetPawn() == nullptr) {
            Error = "Listen Server PIE requires a host player controller and Pawn.";
            return false;
        }

        const auto& Project{*mContext->GetProject()};
        auto Session{std::make_unique<Game::FServerSession>(*mEngine, Project)};
        Game::FLaunchOptions Options{};
        Options.mHost = "127.0.0.1";
        Options.mPort = 0;
        if (!Session->Listen(Options, Error) || !mMultiplayerSession->Start(Project.GetFilePath(), Scene, mOptions.mClientCount, mOptions.mServerDebugDrawing, Session->GetListenPort(), Error)) {
            return false;
        }

        mListenServer = std::move(Session);
        return true;
    }

    bool Editor::FPlayInEditorSession::IsSimulating() const {
        return IsActive() && mMode == EMode::Simulate;
    }

	bool Editor::FPlayInEditorSession::CanToggleEject() const {
		return IsActive() && !mTransitioning && mPlayWindow == nullptr && mViewport != nullptr && mEngine != nullptr && (mPlayMenu == nullptr || !mPlayMenu->mMenu.IsOpen());
	}

	bool Editor::FPlayInEditorSession::ToggleEject() {
		if (!CanToggleEject()) {
			return false;
		}

		Engine::UWorld* World{mEngine->GetWorld(mPlayWorld)};
		const Engine::FWorldContext* Context{mEngine->GetWorldContext(mPlayWorld)};
		const bool LoadingScene{Context != nullptr && Context->IsLoadingScene()};

		if (mMode == EMode::Play) {
			// 플레이어 카메라의 현재 위치와 회전을 에디터 자유 카메라로 이어받아 Eject
			if (World != nullptr) {
				Engine::FEditorCameraState NextCamera{mViewport->GetClient()->GetPerspectiveCamera()};
				bool HasPlayerCamera{};
				FVector Location{};
				FRotator Rotation{};
				Core::FAngle FieldOfView{NextCamera.GetFieldOfView()};

				if (const Engine::APlayerCameraManager* CameraManager{World->GetPlayerCameraManager()}; CameraManager != nullptr && CameraManager->HasCameraCache()) {
					const Engine::FMinimalViewInfo& CachedView{CameraManager->GetCameraCacheView()};
					Location = CachedView.mLocation;
					Rotation = CachedView.mRotation.Rotator();
					FieldOfView = CachedView.mFieldOfView;
					HasPlayerCamera = true;
				} else if (const Engine::UCameraComponent* ActiveCamera{World->GetActiveCamera()}) {
					const Engine::FMinimalViewInfo CameraView{ActiveCamera->GetCameraViewInfo()};
					Location = CameraView.mLocation;
					Rotation = CameraView.mRotation.Rotator();
					FieldOfView = CameraView.mFieldOfView;
					HasPlayerCamera = true;
				}

				if (HasPlayerCamera && NextCamera.Set(Location, Rotation, FieldOfView, NextCamera.GetNearClip(), NextCamera.GetFarClip())) {
					mViewport->GetClient()->SetPerspectiveCamera(NextCamera);
				}
			}

			if (mInput != nullptr) {
				mInput->SetGameInputEnabled(false);
			}

			mViewport->ReleasePlayInput();
			mViewport->SetPlayClient(nullptr);
			mMode = EMode::Simulate;
			mContext->AddLog("Ejected from player (SIE mode)");

			return true;
		}

		// 다시 플레이어 카메라로 복귀하려면 활성 카메라 또는 로딩 컨텍스트가 필요
		if (!LoadingScene && (World == nullptr || World->GetActiveCamera() == nullptr)) {
			mContext->AddLog("Cannot possess player without an active camera");

			return false;
		}

		if (!mGameClient.SetWorld(mPlayWorld)) {
			mContext->AddLog("Cannot attach game viewport client for possess");

			return false;
		}

		mMode = EMode::Play;
		AttachPlayViewport();

		if (mOptions.mCaptureInput && !IsPaused()) {
			mViewport->CapturePlayInput();
		}

		mContext->AddLog("Possessed player (PIE mode)");

		return true;
	}

    /**
     * @brief PIE 실행 월드의 일시정지 여부를 반환합니다.
     */
    bool Editor::FPlayInEditorSession::IsPaused() const {
        const Engine::UWorld* World{mEngine->GetWorld(mPlayWorld)};

        return World != nullptr && World->GetPlayState() == Engine::EWorldPlayState::Paused;
    }

    /**
     * @brief PIE 월드의 핸들을 반환합니다.
     */
    Engine::FWorldHandle Editor::FPlayInEditorSession::GetWorldHandle() const {
        return mPlayWorld;
    }

    /**
     * @brief PIE 월드의 선택과 조회에 사용하는 편집 컨텍스트를 반환합니다.
     */
    Editor::FEditorContext* Editor::FPlayInEditorSession::GetInspectionContext() {
        return &mInspectionContext;
    }

    /**
     * @brief PIE 월드의 입력과 장면 뷰를 처리하는 클라이언트를 반환합니다.
     */
    Engine::FGameViewportClient* Editor::FPlayInEditorSession::GetViewportClient() {
        return &mGameClient;
    }

    /**
     * @brief 편집 객체에 대응하는 PIE 복제 객체의 핸들을 조회합니다.
     */
    CoreUObject::TObjectRef<CoreUObject::UObject> Editor::FPlayInEditorSession::FindPlayObject(CoreUObject::TObjectRef<CoreUObject::UObject> Original) const {
        for (const auto& [Source, Duplicate] : mObjectPairs) {
            if (Source == Original && mContext->ResolveObject(Source) != nullptr && mInspectionContext.ResolveObject(Duplicate) != nullptr) {
                return Duplicate;
            }
        }

        return {};
    }

    /**
     * @brief PIE 복제 객체에 대응하는 원본 편집 객체의 핸들을 조회합니다.
     */
    CoreUObject::TObjectRef<CoreUObject::UObject> Editor::FPlayInEditorSession::FindEditorObject(CoreUObject::TObjectRef<CoreUObject::UObject> Duplicate) const {
        for (const auto& [Source, Copy] : mObjectPairs) {
            if (Copy == Duplicate && mContext->ResolveObject(Source) != nullptr && mInspectionContext.ResolveObject(Copy) != nullptr) {
                return Source;
            }
        }

        return {};
    }

}
