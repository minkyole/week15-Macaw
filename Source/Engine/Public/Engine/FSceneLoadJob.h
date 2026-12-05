#pragma once

#include "Core/Types.h"
#include "Engine/EWorldType.h"
#include "Engine/FWorldSerializer.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <thread>

namespace Asset {
	class FAssetManager;
}

namespace PhysicsRuntime {
	class FClothingSystemRuntimeModuleNv;
	class FPhysicsRuntime;
}

namespace Serialization {
	class FJsonArchive;
}

namespace Engine {

	class FProject;
	class FWorldContext;

	// 점진적 맵 로딩 작업의 현재 단계
	enum class ESceneLoadJobState : Uint8 {
		Idle,
		ParsingAsync,
		PreparingWorld,
		DeserializingActors,
		RegisteringActors,
		Ready,
		Failed
	};

	// 워커 스레드 파일 파싱과 프레임 분할 액터·에셋 등록으로 실제 로딩 진행률을 제공하는 씬 로더
	class FSceneLoadJob {
	public:
		FSceneLoadJob();
		~FSceneLoadJob();

		FSceneLoadJob(const Engine::FSceneLoadJob&) = delete;
		Engine::FSceneLoadJob& operator=(const Engine::FSceneLoadJob&) = delete;

	public:
		// 대상 씬 경로에 대한 점진적 로딩 시작
		bool Start(const std::filesystem::path& ResolvedPath, Engine::FProject* Project, Asset::FAssetManager* Assets, PhysicsRuntime::FPhysicsRuntime* PhysicsRuntime, PhysicsRuntime::FClothingSystemRuntimeModuleNv* ClothingSystem, Engine::EWorldType WorldType);

		// 프레임당 시간 예산 내에서 다음 로딩 단계를 진행
		void Step(float BudgetMilliseconds);

		// 진행 중인 로딩과 워커 스레드를 안전하게 중단
		void Cancel();

		Engine::ESceneLoadJobState GetState() const;
		bool IsActive() const;
		bool IsReady() const;
		bool HasFailed() const;

		// 실제 파싱·역직렬화·등록 완료 비율을 반환
		float GetProgress() const;
		const Core::FString& GetStatusText() const;
		const Core::FString& GetError() const;

		// 완료된 월드 컨텍스트 소유권 이전
		std::unique_ptr<Engine::FWorldContext> TakeContext();

	private:
		void JoinWorker();
		void Fail(const Core::FString& Message);

	private:
		std::filesystem::path mResolvedPath{};
		std::filesystem::path mPartitionManifestPath{};
		bool mUsePersistentJson{};
		Engine::FProject* mProject{};
		Asset::FAssetManager* mAssets{};
		PhysicsRuntime::FPhysicsRuntime* mPhysicsRuntime{};
		PhysicsRuntime::FClothingSystemRuntimeModuleNv* mClothingSystem{};
		Engine::EWorldType mWorldType{Engine::EWorldType::Game};

		std::unique_ptr<Serialization::FJsonArchive> mArchive{};
		std::unique_ptr<Engine::FWorldContext> mLoadedContext{};
		Engine::FWorldIncrementalLoadState mLoadState{};
        Core::TArray<Uint8> mNavigation{};
        Core::TArray<Uint8> mLightmap{};

		std::jthread mParseThread{};
		std::atomic<bool> mParseFinished{};
		bool mParseSucceeded{};
		Core::FString mParseError{};

		Engine::ESceneLoadJobState mState{Engine::ESceneLoadJobState::Idle};
		float mProgress{};
		Core::FString mStatusText{};
		Core::FString mError{};
	};

}
