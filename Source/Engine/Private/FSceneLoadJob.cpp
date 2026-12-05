#include "Engine/FSceneLoadJob.h"
#include "Asset/FAssetFile.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Engine/FWorldContext.h"
#include "Engine/SceneSerializer.h"
#include "Engine/UWorld.h"
#include "Engine/WorldPartition/FWorldPartitionManifest.h"
#include "Engine/WorldPartition/UWorldPartitionSubsystem.h"
#include "Serialization/JsonArchive.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <utility>

namespace Engine {

	FSceneLoadJob::FSceneLoadJob() = default;

	FSceneLoadJob::~FSceneLoadJob() {
		Cancel();
	}

	bool FSceneLoadJob::Start(const std::filesystem::path& ResolvedPath, Engine::FProject* Project, Asset::FAssetManager* Assets, PhysicsRuntime::FPhysicsRuntime* PhysicsRuntime, PhysicsRuntime::FClothingSystemRuntimeModuleNv* ClothingSystem, Engine::EWorldType WorldType) {
		Cancel();

		if (ResolvedPath.empty()) {
			Fail("Scene path is empty");

			return false;
		}

		mResolvedPath = ResolvedPath;
		mPartitionManifestPath.clear();
		mUsePersistentJson = false;

		// 대상 씬에 활성화된 월드 파티션 빌드가 있으면 전체 씬 대신 영속 씬만 비동기 로드
		const std::filesystem::path CandidateManifest{Engine::FWorldPartitionManifest::GetManifestPath(ResolvedPath)};
		std::error_code Code{};

		if (!CandidateManifest.empty() && std::filesystem::is_regular_file(CandidateManifest, Code)) {
			Engine::FWorldPartitionManifest Manifest{};
			Core::FString ManifestError{};

			if (Manifest.LoadFromFile(CandidateManifest, ManifestError) && Manifest.mSettings.mEnabled) {
				const std::filesystem::path PersistentPath{CandidateManifest.parent_path() / Core::FilePath::FromUtf8(Manifest.mPersistentScenePath)};

				if (std::filesystem::is_regular_file(PersistentPath, Code)) {
					mResolvedPath = PersistentPath;
					mPartitionManifestPath = CandidateManifest;
					mUsePersistentJson = true;
				}
			}
		}

		mProject = Project;
		mAssets = Assets;
		mPhysicsRuntime = PhysicsRuntime;
		mClothingSystem = ClothingSystem;
		mWorldType = WorldType;
		mArchive = std::make_unique<Serialization::FJsonArchive>(Core::EArchiveMode::Loading);
		mLoadedContext.reset();
		mLoadState = {};
		mParseFinished.store(false, std::memory_order_release);
		mParseSucceeded = false;
		mParseError.clear();
		mError.clear();
		mProgress = 0.05f;
		mStatusText = "Reading scene file: " + Core::FilePath::ToGenericUtf8(mResolvedPath.filename());
		mState = Engine::ESceneLoadJobState::ParsingAsync;

		// 디스크 읽기와 JSON 파싱은 공유 엔진 상태가 없으므로 워커 스레드에서 비동기 수행
		Serialization::FJsonArchive* ArchivePtr{mArchive.get()};
		const std::filesystem::path PathCopy{mResolvedPath};
		const bool UseRawJson{mUsePersistentJson};

		mParseThread = std::jthread([this, ArchivePtr, PathCopy, UseRawJson]() {
            Core::FString RawContent{};
            Core::TArray<Uint8> Payload{};
            std::span<const Uint8> Bytes{};
            Core::FString Error{};

            if (UseRawJson) {
                std::ifstream File{PathCopy, std::ios::binary};
                if (File) {
                    RawContent.assign(std::istreambuf_iterator<char>{File}, std::istreambuf_iterator<char>{});
                    Bytes = {reinterpret_cast<const Uint8*>(RawContent.data()), RawContent.size()};
                } else {
                    Error = "Could not read persistent scene file";
                }
            } else if (Asset::FAssetFile::Load(PathCopy, Asset::EAssetType::Scene, Payload, Error)) {
                Bytes = Payload;
            }

            std::span<const Uint8> Json{};
            std::span<const Uint8> Navigation{};
            std::span<const Uint8> Lightmap{};
            if (!Error.empty() || !Engine::FSceneSerializer::SplitPayload(Bytes, Json, Navigation, Error, &Lightmap)) {
                mParseError = std::move(Error);
                mParseFinished.store(true, std::memory_order_release);
                return;
            }

            const Core::FString JsonText{reinterpret_cast<const char*>(Json.data()), Json.size()};
			if (!ArchivePtr->Parse(JsonText)) {
				mParseError = ArchivePtr->GetError().empty() ? "Could not parse scene JSON" : ArchivePtr->GetError();
				mParseSucceeded = false;
				mParseFinished.store(true, std::memory_order_release);

				return;
			}

            mNavigation.assign(Navigation.begin(), Navigation.end());
            mLightmap.assign(Lightmap.begin(), Lightmap.end());
			mParseSucceeded = true;
			mParseFinished.store(true, std::memory_order_release);
		});

		return true;
	}

	void FSceneLoadJob::Step(float BudgetMilliseconds) {
		if (mState == Engine::ESceneLoadJobState::Idle || mState == Engine::ESceneLoadJobState::Ready || mState == Engine::ESceneLoadJobState::Failed) {
			return;
		}

		const std::chrono::steady_clock::time_point StartTime{std::chrono::steady_clock::now()};
		const double BudgetMs{static_cast<double>(std::max(BudgetMilliseconds, 1.0f))};

		if (mState == Engine::ESceneLoadJobState::ParsingAsync) {
			if (!mParseFinished.load(std::memory_order_acquire)) {
				// 파싱이 진행 중인 동안 미세한 대기 진행 표시
				mProgress = std::min(mProgress + 0.01f, 0.18f);

				return;
			}

			JoinWorker();

			if (!mParseSucceeded) {
				Fail(mParseError.empty() ? "Scene parsing failed" : mParseError);

				return;
			}

			mProgress = 0.20f;
			mStatusText = "Preparing world...";
			mState = Engine::ESceneLoadJobState::PreparingWorld;

			return;
		}

		if (mState == Engine::ESceneLoadJobState::PreparingWorld) {
			mLoadedContext = std::make_unique<Engine::FWorldContext>(mWorldType);
			Engine::UWorld* World{mLoadedContext->GetWorld()};

			if (mAssets != nullptr && mPhysicsRuntime != nullptr) {
				mAssets->SetPhysicsRuntime(mPhysicsRuntime);
			}

			World->SetClothingSystem(mClothingSystem);
			World->SetProject(mProject);
			World->SetAssets(mAssets);
			World->SetPhysicsRuntime(mPhysicsRuntime);

			if (!Engine::FWorldSerializer::BeginIncrementalLoad(*mArchive, mLoadedContext.get(), mLoadState)) {
				Fail(mArchive->GetError().empty() ? "Could not read world header" : mArchive->GetError());

				return;
			}

			mProgress = 0.25f;
			mStatusText = "Deserializing actors...";
			mState = Engine::ESceneLoadJobState::DeserializingActors;

			return;
		}

		if (mState == Engine::ESceneLoadJobState::DeserializingActors) {
			while (mLoadState.mDeserializedActors < mLoadState.mTotalActors) {
				Core::FString ActorLabel{};

				if (!Engine::FWorldSerializer::StepDeserializeActor(*mArchive, mLoadState, ActorLabel)) {
					Fail(mArchive->GetError().empty() ? "Failed while deserializing actors" : mArchive->GetError());

					return;
				}

				const float Ratio{mLoadState.mTotalActors > 0u ? static_cast<float>(mLoadState.mDeserializedActors) / static_cast<float>(mLoadState.mTotalActors) : 1.0f};
				mProgress = 0.25f + 0.25f * Ratio;
				mStatusText = ActorLabel.empty() ? "Deserializing actors..." : ("Reading " + ActorLabel);

				const std::chrono::duration<double, std::milli> Elapsed{std::chrono::steady_clock::now() - StartTime};

				if (Elapsed.count() >= BudgetMs) {
					return;
				}
			}

			if (!Engine::FWorldSerializer::FinalizeDeserializedActors(*mArchive, mLoadState)) {
				Fail(mArchive->GetError().empty() ? "Failed while binding scene references" : mArchive->GetError());

				return;
			}

			mProgress = 0.50f;
			mStatusText = "Loading assets and registering actors...";
			mState = Engine::ESceneLoadJobState::RegisteringActors;

			return;
		}

		if (mState == Engine::ESceneLoadJobState::RegisteringActors) {
			const Uint32 TotalPending{static_cast<Uint32>(mLoadState.mPendingActors.size())};

			while (mLoadState.mRegisteredActors < TotalPending) {
				Core::FString ActorLabel{};

				if (!Engine::FWorldSerializer::StepRegisterActor(*mArchive, mLoadedContext.get(), mLoadState, ActorLabel)) {
					Fail(mArchive->GetError().empty() ? "Failed while registering actors" : mArchive->GetError());

					return;
				}

				const float Ratio{TotalPending > 0u ? static_cast<float>(mLoadState.mRegisteredActors) / static_cast<float>(TotalPending) : 1.0f};
				mProgress = 0.50f + 0.40f * Ratio;
				mStatusText = ActorLabel.empty() ? "Loading assets..." : ("Loading " + ActorLabel);

				const std::chrono::duration<double, std::milli> Elapsed{std::chrono::steady_clock::now() - StartTime};

				if (Elapsed.count() >= BudgetMs) {
					return;
				}
			}

			if (!Engine::FWorldSerializer::EndIncrementalLoad(*mArchive, mLoadedContext.get(), mLoadState)) {
				Fail(mArchive->GetError().empty() ? "Failed while finalizing world settings" : mArchive->GetError());

				return;
			}

			if (mArchive->HasField("PerspectiveCamera") && mArchive->BeginObject("PerspectiveCamera")) {
				mLoadedContext->GetEditorCamera().Serialize(*mArchive);
				mArchive->EndObject();
			}

            Core::FString BakedDataError{};
            const Core::TArray<Uint8> Navigation{std::move(mNavigation)};
            const Core::TArray<Uint8> Lightmap{std::move(mLightmap)};
            if (!Engine::FSceneSerializer::LoadBakedData(*mLoadedContext, Navigation, Lightmap, BakedDataError)) {
                Fail(BakedDataError);
                return;
            }

			if (!mPartitionManifestPath.empty() && mLoadedContext != nullptr && mLoadedContext->GetWorld() != nullptr) {
				Core::FString PartitionError{};
				Engine::UWorldPartitionSubsystem* Partition{mLoadedContext->GetWorld()->GetSubsystem<Engine::UWorldPartitionSubsystem>()};

				if (Partition == nullptr || !Partition->InitializeFromManifest(mPartitionManifestPath, PartitionError)) {
					Fail(PartitionError.empty() ? "Could not initialize World Partition subsystem" : PartitionError);

					return;
				}
			}

			mArchive.reset();
			mLoadState = {};
			mProgress = 0.92f;
			mStatusText = "Starting destination level...";
			mState = Engine::ESceneLoadJobState::Ready;
		}
	}

	void FSceneLoadJob::Cancel() {
		JoinWorker();
        Core::TArray<Uint8>{}.swap(mNavigation);
        Core::TArray<Uint8>{}.swap(mLightmap);
		mLoadedContext.reset();
		mArchive.reset();
		mLoadState = {};
		mState = Engine::ESceneLoadJobState::Idle;
		mProgress = 0.0f;
		mStatusText.clear();
		mError.clear();
		mParseError.clear();
		mParseFinished.store(false, std::memory_order_release);
		mParseSucceeded = false;
	}

	Engine::ESceneLoadJobState FSceneLoadJob::GetState() const {
		return mState;
	}

	bool FSceneLoadJob::IsActive() const {
		return mState == Engine::ESceneLoadJobState::ParsingAsync || mState == Engine::ESceneLoadJobState::PreparingWorld || mState == Engine::ESceneLoadJobState::DeserializingActors || mState == Engine::ESceneLoadJobState::RegisteringActors;
	}

	bool FSceneLoadJob::IsReady() const {
		return mState == Engine::ESceneLoadJobState::Ready;
	}

	bool FSceneLoadJob::HasFailed() const {
		return mState == Engine::ESceneLoadJobState::Failed;
	}

	float FSceneLoadJob::GetProgress() const {
		return mProgress;
	}

	const Core::FString& FSceneLoadJob::GetStatusText() const {
		return mStatusText;
	}

	const Core::FString& FSceneLoadJob::GetError() const {
		return mError;
	}

	std::unique_ptr<Engine::FWorldContext> FSceneLoadJob::TakeContext() {
		return std::move(mLoadedContext);
	}

	void FSceneLoadJob::JoinWorker() {
		if (mParseThread.joinable()) {
			mParseThread.join();
		}
	}

	void FSceneLoadJob::Fail(const Core::FString& Message) {
		JoinWorker();
		mLoadedContext.reset();
		mArchive.reset();
		mLoadState = {};
		mError = Message;
		mStatusText = Message;
		mState = Engine::ESceneLoadJobState::Failed;
	}

}
