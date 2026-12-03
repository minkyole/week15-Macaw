/**
 * @file FWorldContext.cpp
 * @brief 하나의 월드와 엔진 식별자를 연결하는 수명 경계입니다.
 * @ingroup Engine
 */

#include "Engine/FWorldContext.h"
#include "Engine/FSceneLoadJob.h"
#include "Engine/UGameInstance.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"
#include "Core/Base/ErrorHandler.h"
#include "Engine/Reflection/RegisterEngine.h"
#include "CoreUObject/Reflection/NewObject.h"

#include <utility>

namespace Engine {

    /**
     * @brief FWorldContext의 초기 상태와 전달받은 의존성을 구성합니다.
     */
    Engine::FWorldContext::FWorldContext(Engine::EWorldType Type)
		: mWorldType{Type} {
        Engine::ReflectionModules::RegisterEngine();

        mWorld = CoreUObject::NewObject<Engine::UWorld>();

        if (mWorld == nullptr) {
            Core::ErrorHandler::Fatal("World", "World creation failed");
        }

        mWorld->mWorldType = Type;
        mWorld->SetName(Type == Engine::EWorldType::Editor ? "EditorWorld" : "World");

        auto Level{CoreUObject::NewObject<Engine::ULevel>()};

        if (Level == nullptr) {
            Core::ErrorHandler::Fatal("World", "Persistent level creation failed");
        }

        Level->SetName("PersistentLevel");

        if (!mWorld->SetPersistentLevel(std::move(Level))) {
            Core::ErrorHandler::Fatal("World", "Persistent level initialization failed");
        }
    }

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    Engine::FWorldContext::~FWorldContext() {
		CancelSceneLoadJob();
		ShutdownGameInstance();
	}

    /**
     * @brief 현재 소속되거나 관리하는 월드의 비소유 주소를 반환합니다.
     */
    Engine::UWorld* Engine::FWorldContext::GetWorld() const {
        return mWorld.get();
    }

	Engine::EWorldType Engine::FWorldContext::GetWorldType() const {
		return mWorld != nullptr ? mWorld->GetWorldType() : mWorldType;
	}

	bool Engine::FWorldContext::SetNetMode(Engine::ENetMode NetMode) {
		if (mHandle.IsValid() || mWorld == nullptr || mWorld->GetPlayState() != Engine::EWorldPlayState::Stopped || (mWorldType != Engine::EWorldType::Game && mWorldType != Engine::EWorldType::PIE)) {
			return false;
		}

		mNetMode = NetMode;
		mWorld->mNetMode = NetMode;
		return true;
	}

    /**
     * @brief 엔진에 등록된 컨텍스트의 월드 핸들을 반환합니다.
     */
    Engine::FWorldHandle Engine::FWorldContext::GetHandle() const {
        return mHandle;
    }

    /**
     * @brief 엔진이 발급한 식별자를 컨텍스트와 월드에 함께 반영합니다.
     */
    void Engine::FWorldContext::SetHandle(Engine::FWorldHandle Handle) {
        mHandle = Handle;

		if (mWorld != nullptr) {
			mWorld->mWorldHandle = Handle;
		}
    }

    /**
     * @brief 장면의 편집 카메라 상태를 반환합니다.
     */
    Engine::FEditorCameraState& Engine::FWorldContext::GetEditorCamera() {
        return mEditorCamera;
    }

    /**
     * @brief 장면의 편집 카메라 상태를 반환합니다.
     */
    const Engine::FEditorCameraState& Engine::FWorldContext::GetEditorCamera() const {
        return mEditorCamera;
    }

	Engine::FLevelTransitionState& Engine::FWorldContext::GetTransitionState() {
		return mTransitionState;
	}

	const Engine::FLevelTransitionState& Engine::FWorldContext::GetTransitionState() const {
		return mTransitionState;
	}

	void Engine::FWorldContext::ResetTransitionState() {
		CancelSceneLoadJob();
		mTransitionState.mPhase = Engine::ELevelTransitionPhase::Idle;
		mTransitionState.mPendingRequest = {};
		mTransitionState.mTransitionFramesRendered = 0u;
		mTransitionState.mLastStepTick = 0u;
		mTransitionState.mLoadingTitle.clear();
		mTransitionState.mLoadingSubtitle.clear();
		mTransitionState.mLoadingWidgetAssetPath.clear();
		mTransitionState.mRestorePaused = false;
	}

	Engine::FSceneLoadJob* Engine::FWorldContext::GetSceneLoadJob() const {
		return mSceneLoadJob.get();
	}

	void Engine::FWorldContext::SetSceneLoadJob(std::unique_ptr<Engine::FSceneLoadJob> Job) {
		CancelSceneLoadJob();
		mSceneLoadJob = std::move(Job);
	}

	void Engine::FWorldContext::CancelSceneLoadJob() {
		if (mSceneLoadJob != nullptr) {
			mSceneLoadJob->Cancel();
			mSceneLoadJob.reset();
		}
	}

	bool Engine::FWorldContext::IsLoadingScene() const {
		return mTransitionState.mPhase == Engine::ELevelTransitionPhase::PendingLoadingScreen || mTransitionState.mPhase == Engine::ELevelTransitionPhase::LoadingSceneAsync;
	}

	Engine::UGameInstance* Engine::FWorldContext::GetGameInstance() const {
		return mGameInstance.get();
	}

	Engine::UGameInstance* Engine::FWorldContext::InitializeGameInstance() {
		if (mGameInstance == nullptr) {
			mGameInstance = CoreUObject::NewObject<Engine::UGameInstance>();

			if (mGameInstance != nullptr) {
				mGameInstance->SetName("GameInstance");
			}
		}

		if (mGameInstance != nullptr) {
			mGameInstance->SetCurrentWorld(mWorld.get());

			if (!mGameInstance->IsInitialized()) {
				mGameInstance->Init();
			}

			if (mWorld != nullptr) {
				mWorld->mGameInstance = mGameInstance.get();
			}
		}

		return mGameInstance.get();
	}

	void Engine::FWorldContext::ShutdownGameInstance() {
		if (mWorld != nullptr) {
			mWorld->mGameInstance = nullptr;
		}

		if (mGameInstance != nullptr) {
			mGameInstance->Shutdown();
			mGameInstance.reset();
		}
	}

	std::unique_ptr<Engine::UWorld> Engine::FWorldContext::SwapWorld(std::unique_ptr<Engine::UWorld> NextWorld) {
		if (NextWorld == nullptr) {
			return nullptr;
		}

		std::unique_ptr<Engine::UWorld> Previous{DetachWorld()};
		AttachWorld(std::move(NextWorld));

		return Previous;
	}

	std::unique_ptr<Engine::UWorld> Engine::FWorldContext::DetachWorld() {
		std::unique_ptr<Engine::UWorld> Previous{std::move(mWorld)};

		if (Previous != nullptr) {
			Previous->mWorldHandle = {};
			Previous->mGameInstance = nullptr;
		}

		if (mGameInstance != nullptr) {
			mGameInstance->SetCurrentWorld(nullptr);
		}

		return Previous;
	}

	void Engine::FWorldContext::AttachWorld(std::unique_ptr<Engine::UWorld> NextWorld) {
		mWorld = std::move(NextWorld);

		if (mWorld != nullptr) {
			mWorldType = mWorld->GetWorldType();
			mWorld->mNetMode = mNetMode;
			mWorld->mWorldHandle = mHandle;
			mWorld->mGameInstance = mGameInstance.get();
		}

		if (mGameInstance != nullptr) {
			mGameInstance->SetCurrentWorld(mWorld.get());
		}
	}

}
