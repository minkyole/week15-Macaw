#include "Engine/ATeleportVolume.h"
#include "Core/Log/Log.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/APawn.h"
#include "Engine/APlayerStart.h"
#include "Engine/Component/UBoxComponent.h"
#include "Engine/Component/UMovementComponent.h"
#include "Engine/Component/UPrimitiveComponent.h"
#include "Engine/Component/UVehicleMovementComponent.h"
#include "Engine/Subsystem/ULoadingScreenSubsystem.h"
#include "Engine/UGameInstance.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"
#include "Engine/WorldPartition/UWorldPartitionSubsystem.h"
#include "PhysicsRuntime/FPhysicsScene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace Engine {

	namespace {
		DEFINE_LOG_CATEGORY_STATIC(LogTeleportVolume, Log, All);

		Core::FString TrimWhitespace(const Core::FString& Text) {
			const std::size_t First{Text.find_first_not_of(" \t\r\n")};
			if (First == Core::FString::npos) {
				return {};
			}
			const std::size_t Last{Text.find_last_not_of(" \t\r\n")};
			return Text.substr(First, Last - First + 1);
		}

		// 목적지 아래에 실제 물리 바닥 충돌체가 준비됐는지 하향 스윕으로 확인
		bool HasArrivalGroundCollision(const Engine::UWorld& World, const FVector& Destination) {
			const PhysicsRuntime::FPhysicsScene* PhysicsScene{World.GetPhysicsScene()};
			if (PhysicsScene == nullptr) {
				return true;
			}

			const FVector Start{Destination.x, Destination.y, Destination.z + 40.0f};
			const FVector Delta{0.0f, 0.0f, -140.0f};
			PhysicsRuntime::FBodySweepHit Hit{};
			return PhysicsScene->SweepSphere(Start, Delta, Core::FLength::FromBase(0.25f), Hit);
		}
	}

	ATeleportVolume::ATeleportVolume() {
		GetPrimaryActorTick().SetCanEverTick(true);
	}

	ATeleportVolume::~ATeleportVolume() = default;

	bool ATeleportVolume::InitializeDefaultComponents() {
		if (!GetComponents().empty()) {
			return false;
		}

		std::unique_ptr<Engine::UBoxComponent> TriggerBox{CoreUObject::NewObject<Engine::UBoxComponent>()};
		TriggerBox->SetName("TriggerBox");
		TriggerBox->SetBoxExtent({2.5f, 2.5f, 2.0f});
		TriggerBox->SetGenerateOverlapEvents(true);
		TriggerBox->SetHiddenInGame(false);
		TriggerBox->SetDrawOnlyIfSelected(false);
		TriggerBox->SetShapeColor({0.75f, 0.30f, 1.0f, 1.0f});

		return AddComponent(std::move(TriggerBox));
	}

	void ATeleportVolume::BeginPlay() {
		Engine::AActor::BeginPlay();
		mCooldownRemaining = 0.0f;
		mTeleportInProgress = false;
		mPendingElapsed = 0.0f;
		mPendingActor.Reset();
		mPendingTargetVolume.Reset();
		mPendingSourceName.clear();
		mGraceSourceName.clear();
		mGraceSourceRemaining = 0.0f;
		mCellsReadyElapsed = 0.0f;
		mArrivalSettleFrames = 0u;
		mPendingUsedLoadingScreen = false;

		if (Engine::UBoxComponent* TriggerBox{GetTriggerBox()}) {
			mOverlapHandle = TriggerBox->GetOnComponentBeginOverlap().AddDynamic(this, &Engine::ATeleportVolume::HandleBeginOverlap);
		}
	}

	void ATeleportVolume::Tick(float DeltaTime) {
		Engine::AActor::Tick(DeltaTime);

		if (mCooldownRemaining > 0.0f && std::isfinite(DeltaTime) && DeltaTime > 0.0f) {
			mCooldownRemaining = std::max(0.0f, mCooldownRemaining - DeltaTime);
		}

		if (!mGraceSourceName.empty() && std::isfinite(DeltaTime) && DeltaTime > 0.0f) {
			mGraceSourceRemaining = std::max(0.0f, mGraceSourceRemaining - DeltaTime);

			if (mGraceSourceRemaining <= 0.0f) {
				if (Engine::UWorld* GraceWorld{GetWorld()}) {
					if (Engine::UWorldPartitionSubsystem* GracePartition{GraceWorld->GetSubsystem<Engine::UWorldPartitionSubsystem>()}) {
						GracePartition->RemoveStreamingSource(mGraceSourceName);
					}
				}

				mGraceSourceName.clear();
			}
		}

		if (!mTeleportInProgress) {
			return;
		}

		Engine::UWorld* World{GetWorld()};
		Engine::AActor* TargetActor{mPendingActor.Get()};

		if (World == nullptr || TargetActor == nullptr || TargetActor->IsPendingDestroy()) {
			CancelPendingTeleport();
			return;
		}

		if (std::isfinite(DeltaTime) && DeltaTime > 0.0f) {
			mPendingElapsed += DeltaTime;
		}

		// 목적지 셀이 로딩되는 동안 대상 액터가 미끄러지지 않도록 속도를 억제
		if (mResetVelocity) {
			ResetActorMotion(*TargetActor);
		}

		Engine::UWorldPartitionSubsystem* Partition{World->GetSubsystem<Engine::UWorldPartitionSubsystem>()};
		Uint32 ActivatedCount{};
		Uint32 RequiredCount{};
		bool CellsReady{true};

		if (Partition != nullptr && Partition->IsPartitionActive() && Partition->QueryActivationProgressAtPosition(mPendingTransform.mLocation, ActivatedCount, RequiredCount)) {
			CellsReady = (RequiredCount == 0u || ActivatedCount >= RequiredCount);

			if (mPendingUsedLoadingScreen) {
				if (Engine::UGameInstance* GameInstance{World->GetGameInstance()}) {
					if (Engine::ULoadingScreenSubsystem* Loading{GameInstance->GetSubsystem<Engine::ULoadingScreenSubsystem>()}) {
						const float Ratio{RequiredCount > 0u ? (static_cast<float>(ActivatedCount) / static_cast<float>(RequiredCount)) : 1.0f};
						char StatusText[128]{};
						std::snprintf(StatusText, sizeof(StatusText), "Streaming destination cells (%u / %u)", ActivatedCount, RequiredCount);
						Loading->SetLoadingProgress(std::clamp(Ratio * 0.92f, 0.05f, 0.95f), StatusText, false);
					}
				}
			}
		}

		// 셀 활성화 후 물리 바닥과 렌더 정착 프레임까지 확인
		bool ReadyToArrive{};

		if (CellsReady) {
			if (std::isfinite(DeltaTime) && DeltaTime > 0.0f) {
				mCellsReadyElapsed += DeltaTime;
			}

			const bool GroundReady{RequiredCount == 0u || HasArrivalGroundCollision(*World, mPendingTransform.mLocation) || mCellsReadyElapsed >= 1.5f};

			if (GroundReady) {
				if (mArrivalSettleFrames == 0u) {
					World->SendAllEndOfFrameUpdates();
				}

				++mArrivalSettleFrames;
				ReadyToArrive = (mArrivalSettleFrames >= 2u);
			}
		} else {
			mCellsReadyElapsed = 0.0f;
			mArrivalSettleFrames = 0u;
		}

		// 모든 목적지 셀이 활성화되거나 제한 시간을 초과하면 순간이동을 마무리
		if (ReadyToArrive || mPendingElapsed >= 15.0f) {
			if (!CellsReady && Partition != nullptr && Partition->IsPartitionActive()) {
				Core::FString SyncError{};
				Partition->PrepareLocationForTeleport(mPendingTransform.mLocation, SyncError);
				World->SendAllEndOfFrameUpdates();
			}

			CompletePendingTeleport();
		}
	}

	void ATeleportVolume::EndPlay() {
		CancelPendingTeleport();

		if (mOverlapHandle != 0) {
			if (Engine::UBoxComponent* TriggerBox{GetTriggerBox()}) {
				TriggerBox->GetOnComponentBeginOverlap().Remove(mOverlapHandle);
			}

			mOverlapHandle = {};
		}

		mCooldownRemaining = 0.0f;
		Engine::AActor::EndPlay();
	}

	const Core::FString& ATeleportVolume::GetTargetPlayerStartTag() const {
		return mTargetPlayerStartTag;
	}

	bool ATeleportVolume::SetTargetPlayerStartTag(const Core::FString& Tag) {
		if (Tag.find('\0') != Core::FString::npos) {
			return false;
		}

		mTargetPlayerStartTag = Tag;
		return true;
	}

	const Core::FString& ATeleportVolume::GetTargetActorName() const {
		return mTargetActorName;
	}

	bool ATeleportVolume::SetTargetActorName(const Core::FString& Name) {
		if (Name.find('\0') != Core::FString::npos) {
			return false;
		}

		mTargetActorName = Name;
		return true;
	}

	const FVector& ATeleportVolume::GetTargetLocation() const {
		return mTargetLocation;
	}

	bool ATeleportVolume::SetTargetLocation(const FVector& Location) {
		if (!Location.IsFinite()) {
			return false;
		}

		mTargetLocation = Location;
		return true;
	}

	const FRotator& ATeleportVolume::GetTargetRotation() const {
		return mTargetRotation;
	}

	bool ATeleportVolume::SetTargetRotation(const FRotator& Rotation) {
		if (!std::isfinite(Rotation.pitch) || !std::isfinite(Rotation.yaw) || !std::isfinite(Rotation.roll)) {
			return false;
		}

		mTargetRotation = Rotation;
		return true;
	}

	float ATeleportVolume::GetArrivalZOffset() const {
		return mArrivalZOffset;
	}

	bool ATeleportVolume::SetArrivalZOffset(float Offset) {
		if (!std::isfinite(Offset)) {
			return false;
		}

		mArrivalZOffset = Offset;
		return true;
	}

	bool ATeleportVolume::ShouldApplyTargetRotation() const {
		return mApplyTargetRotation;
	}

	bool ATeleportVolume::SetApplyTargetRotation(bool Apply) {
		mApplyTargetRotation = Apply;
		return true;
	}

	bool ATeleportVolume::ShouldResetVelocity() const {
		return mResetVelocity;
	}

	bool ATeleportVolume::SetResetVelocity(bool Reset) {
		mResetVelocity = Reset;
		return true;
	}

	bool ATeleportVolume::IsPawnOnly() const {
		return mPawnOnly;
	}

	bool ATeleportVolume::SetPawnOnly(bool PawnOnly) {
		mPawnOnly = PawnOnly;
		return true;
	}

	bool ATeleportVolume::IsTeleportEnabled() const {
		return mEnabled;
	}

	bool ATeleportVolume::SetTeleportEnabled(bool Enabled) {
		mEnabled = Enabled;
		return true;
	}

	float ATeleportVolume::GetCooldownSeconds() const {
		return mCooldownSeconds;
	}

	bool ATeleportVolume::SetCooldownSeconds(float Seconds) {
		if (!std::isfinite(Seconds) || Seconds < 0.0f) {
			return false;
		}

		mCooldownSeconds = Seconds;
		return true;
	}

	bool ATeleportVolume::ShouldUseLoadingScreen() const {
		return mUseLoadingScreen;
	}

	bool ATeleportVolume::SetUseLoadingScreen(bool UseLoadingScreen) {
		mUseLoadingScreen = UseLoadingScreen;
		return true;
	}

	const Core::FString& ATeleportVolume::GetLoadingWidgetAssetPath() const {
		return mLoadingWidgetAssetPath;
	}

	bool ATeleportVolume::SetLoadingWidgetAssetPath(const Core::FString& Path) {
		if (Path.find('\0') != Core::FString::npos) {
			return false;
		}

		mLoadingWidgetAssetPath = Path;
		return true;
	}

	Engine::UBoxComponent* ATeleportVolume::GetTriggerBox() const {
		for (const auto& Component : GetComponents()) {
			if (Engine::UBoxComponent* Box{CoreUObject::Cast<Engine::UBoxComponent>(Component.get())}) {
				return Box;
			}
		}

		return nullptr;
	}

	void ATeleportVolume::NotifyIncomingArrival() {
		mCooldownRemaining = std::max(mCooldownRemaining, std::max(0.5f, mCooldownSeconds));
	}

	bool ATeleportVolume::ResolveDestination(FTransform& OutTransform, Engine::ATeleportVolume*& OutTargetVolume) const {
		OutTransform = FTransform{mTargetLocation, FQuat{mTargetRotation}, FVector{1.0f, 1.0f, 1.0f}};
		OutTargetVolume = nullptr;

		const Engine::UWorld* World{GetWorld()};
		if (World == nullptr) {
			return false;
		}

		const Core::FString TargetTag{TrimWhitespace(mTargetPlayerStartTag)};
		const Core::FString TargetName{TrimWhitespace(mTargetActorName)};

		// 태그가 지정된 플레이어 스타트를 우선 탐색하며 지정 시 직접 좌표는 사용하지 않음
		if (!TargetTag.empty()) {
			Core::FString AvailableStarts{};

			for (const Engine::ULevel* Level : World->GetActiveLevels()) {
				if (Level == nullptr) {
					continue;
				}

				for (const auto& Candidate : Level->GetActors()) {
					const Engine::APlayerStart* Start{CoreUObject::Cast<Engine::APlayerStart>(Candidate.get())};
					if (Start == nullptr || Start->IsPendingDestroy() || !Start->IsEnabledForNetMode(World->GetNetMode())) {
						continue;
					}

					const Core::FString StartTag{TrimWhitespace(Start->GetPlayerStartTag())};
					if (!AvailableStarts.empty()) {
						AvailableStarts += ", ";
					}
					AvailableStarts += Start->GetName() + "(Tag='" + StartTag + "')";

					if (StartTag == TargetTag) {
						OutTransform = Start->GetActorTransform();
						MACAW_LOG(LogTeleportVolume, Log, "[TeleportVolume] '{}' matched PlayerStart '{}' (Tag='{}') at ({:.2f}, {:.2f}, {:.2f}). Ignoring TargetLocation.",
							GetName(), Start->GetName(), TargetTag, OutTransform.mLocation.x, OutTransform.mLocation.y, OutTransform.mLocation.z);
						return true;
					}
				}
			}

			MACAW_LOG(LogTeleportVolume, Warning, "[TeleportVolume] '{}' could NOT find PlayerStart with Tag='{}'. Available PlayerStarts: [{}]. Teleport aborted.",
				GetName(), TargetTag, AvailableStarts.empty() ? "None" : AvailableStarts);
			return false;
		}

		// 지정된 대상 액터 이름으로 목적지를 탐색하며 상대 포탈이면 쿨다운 연동
		if (!TargetName.empty()) {
			for (const Engine::ULevel* Level : World->GetActiveLevels()) {
				if (Level == nullptr) {
					continue;
				}

				for (const auto& Candidate : Level->GetActors()) {
					if (Candidate != nullptr && Candidate.get() != this && !Candidate->IsPendingDestroy() && Candidate->GetName() == TargetName) {
						OutTransform = Candidate->GetActorTransform();
						OutTargetVolume = CoreUObject::Cast<Engine::ATeleportVolume>(Candidate.get());
						MACAW_LOG(LogTeleportVolume, Log, "[TeleportVolume] '{}' matched target actor '{}' at ({:.2f}, {:.2f}, {:.2f}).",
							GetName(), TargetName, OutTransform.mLocation.x, OutTransform.mLocation.y, OutTransform.mLocation.z);
						return true;
					}
				}
			}

			MACAW_LOG(LogTeleportVolume, Warning, "[TeleportVolume] '{}' could NOT find target actor '{}'. Teleport aborted.", GetName(), TargetName);
			return false;
		}

		MACAW_LOG(LogTeleportVolume, Log, "[TeleportVolume] '{}' using direct TargetLocation ({:.2f}, {:.2f}, {:.2f}).",
			GetName(), OutTransform.mLocation.x, OutTransform.mLocation.y, OutTransform.mLocation.z);
		return true;
	}

	void ATeleportVolume::ResetActorMotion(Engine::AActor& TargetActor) const {
		for (const auto& Component : TargetActor.GetComponents()) {
			if (Component == nullptr) {
				continue;
			}

			if (Engine::UVehicleMovementComponent* Vehicle{CoreUObject::Cast<Engine::UVehicleMovementComponent>(Component.get())}) {
				Vehicle->ResetDrive();
			}

			if (Engine::UMovementComponent* Movement{CoreUObject::Cast<Engine::UMovementComponent>(Component.get())}) {
				Movement->SetVelocity({});
			}
		}

		if (Engine::UPrimitiveComponent* RootPrimitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(TargetActor.GetRootComponent())}) {
			RootPrimitive->SetPhysicsLinearVelocity({});
			RootPrimitive->SetPhysicsAngularVelocity({});
		}
	}

	void ATeleportVolume::HandleBeginOverlap(Engine::UPrimitiveComponent*, Engine::AActor* OtherActor, Engine::UPrimitiveComponent*) {
		if (!mEnabled || mTeleportInProgress || mCooldownRemaining > 0.0f || OtherActor == nullptr || OtherActor == this) {
			return;
		}

		Engine::UWorld* World{GetWorld()};
		if (World == nullptr) {
			return;
		}

		if (mPawnOnly && CoreUObject::Cast<Engine::APawn>(OtherActor) == nullptr && OtherActor != World->GetInputTarget()) {
			MACAW_LOG(LogTeleportVolume, Log, "[TeleportVolume] '{}' ignored non-pawn overlap from '{}'.", GetName(), OtherActor->GetName());
			return;
		}

		MACAW_LOG(LogTeleportVolume, Log, "[TeleportVolume] '{}' overlap triggered by '{}' (Tag='{}', TargetActor='{}').",
			GetName(), OtherActor->GetName(), mTargetPlayerStartTag, mTargetActorName);

		FTransform TargetTransform{};
		Engine::ATeleportVolume* TargetVolume{};
		if (!ResolveDestination(TargetTransform, TargetVolume)) {
			return;
		}

		mPendingActor = CoreUObject::MakeObjectRef(OtherActor);
		mPendingTargetVolume = CoreUObject::MakeObjectRef(TargetVolume);
		mPendingTransform = TargetTransform;
		mPendingElapsed = 0.0f;
		mPendingSourceName.clear();
		mCellsReadyElapsed = 0.0f;
		mArrivalSettleFrames = 0u;
		mPendingUsedLoadingScreen = false;

		Engine::UWorldPartitionSubsystem* Partition{World->GetSubsystem<Engine::UWorldPartitionSubsystem>()};
		Uint32 ActivatedCount{};
		Uint32 RequiredCount{};
		const bool NeedsStreaming{Partition != nullptr && Partition->IsPartitionActive() && Partition->QueryActivationProgressAtPosition(TargetTransform.mLocation, ActivatedCount, RequiredCount) && ActivatedCount < RequiredCount};

		if (NeedsStreaming && mUseLoadingScreen) {
			const Engine::FWorldPartitionSettings& Settings{Partition->GetManifest().mSettings};
			Engine::FStreamingSource Source{};
			mPendingSourceName = "Teleport_" + GetGuid().ToString();
			Source.mName = mPendingSourceName;
			Source.mPosition = TargetTransform.mLocation;
			Source.mActivationRange = Settings.mActivationRange;
			Source.mLoadRange = Settings.mLoadRange;
			Source.mUnloadRange = Settings.mUnloadRange;
			Source.mPriority = 10;
			Source.mEnabled = true;
			Partition->AddStreamingSource(Source);

			if (Engine::UGameInstance* GameInstance{World->GetGameInstance()}) {
				if (Engine::ULoadingScreenSubsystem* Loading{GameInstance->GetSubsystem<Engine::ULoadingScreenSubsystem>()}) {
					if (!mLoadingWidgetAssetPath.empty()) {
						Loading->BeginLoadingWithAsset(World->GetAssets(), mLoadingWidgetAssetPath, "Teleporting...", "Streaming destination area");
					} else {
						Loading->BeginFullScreenLoading("Teleporting...", "Streaming destination area");
					}
					Loading->SetLoadingProgress(0.05f, "Streaming destination cells...", true);
					mPendingUsedLoadingScreen = true;
				}
			}

			if (mResetVelocity) {
				ResetActorMotion(*OtherActor);
			}

			mTeleportInProgress = true;
			return;
		}

		if (NeedsStreaming) {
			Core::FString SyncError{};
			Partition->PrepareLocationForTeleport(TargetTransform.mLocation, SyncError);
		}

		CompletePendingTeleport();
	}

	void ATeleportVolume::CompletePendingTeleport() {
		Engine::UWorld* World{GetWorld()};
		Engine::AActor* TargetActor{mPendingActor.Get()};
		Engine::ATeleportVolume* TargetVolume{mPendingTargetVolume.Get()};

		if (TargetActor != nullptr && !TargetActor->IsPendingDestroy()) {
			const FTransform CurrentTransform{TargetActor->GetActorTransform()};
			const FVector BeforeLocation{CurrentTransform.mLocation};
			FTransform FinalTransform{};
			FinalTransform.mLocation = mPendingTransform.mLocation + FVector{0.0f, 0.0f, mArrivalZOffset};
			FinalTransform.mRotation = mApplyTargetRotation ? mPendingTransform.mRotation : CurrentTransform.mRotation;
			FinalTransform.mScale = CurrentTransform.mScale;

			if (mResetVelocity) {
				ResetActorMotion(*TargetActor);
			}

			const bool Moved{TargetActor->SetActorTransform(FinalTransform)};

			if (mResetVelocity) {
				ResetActorMotion(*TargetActor);
			}

			if (World != nullptr) {
				World->SendAllEndOfFrameUpdates();
			}

			const FVector AfterLocation{TargetActor->GetActorLocation()};
			MACAW_LOG(LogTeleportVolume, Log, "[TeleportVolume] '{}' teleported '{}' (SetActorTransform={}): ({:.2f}, {:.2f}, {:.2f}) -> target ({:.2f}, {:.2f}, {:.2f}), actual ({:.2f}, {:.2f}, {:.2f}).",
				GetName(), TargetActor->GetName(), Moved ? "true" : "false",
				BeforeLocation.x, BeforeLocation.y, BeforeLocation.z,
				FinalTransform.mLocation.x, FinalTransform.mLocation.y, FinalTransform.mLocation.z,
				AfterLocation.x, AfterLocation.y, AfterLocation.z);
		}

		// 도착 직후 플레이어 스트리밍 소스가 갱신될 때까지 목적지 소스를 잠시 유지
		if (!mPendingSourceName.empty()) {
			if (!mGraceSourceName.empty() && mGraceSourceName != mPendingSourceName && World != nullptr) {
				if (Engine::UWorldPartitionSubsystem* Partition{World->GetSubsystem<Engine::UWorldPartitionSubsystem>()}) {
					Partition->RemoveStreamingSource(mGraceSourceName);
				}
			}

			mGraceSourceName = mPendingSourceName;
			mGraceSourceRemaining = 1.5f;
		}

		if (mPendingUsedLoadingScreen && World != nullptr) {
			if (Engine::UGameInstance* GameInstance{World->GetGameInstance()}) {
				if (Engine::ULoadingScreenSubsystem* Loading{GameInstance->GetSubsystem<Engine::ULoadingScreenSubsystem>()}) {
					Loading->SetLoadingProgress(1.0f, "Arrived", true);
					Loading->FinishLoadingWithFade(0.25f);
				}
			}
		}

		mCooldownRemaining = std::max(0.0f, mCooldownSeconds);
		if (TargetVolume != nullptr) {
			TargetVolume->NotifyIncomingArrival();
		}

		mTeleportInProgress = false;
		mPendingElapsed = 0.0f;
		mCellsReadyElapsed = 0.0f;
		mArrivalSettleFrames = 0u;
		mPendingActor.Reset();
		mPendingTargetVolume.Reset();
		mPendingSourceName.clear();
		mPendingUsedLoadingScreen = false;
	}

	void ATeleportVolume::CancelPendingTeleport() {
		Engine::UWorld* World{GetWorld()};

		if (World != nullptr) {
			if (Engine::UWorldPartitionSubsystem* Partition{World->GetSubsystem<Engine::UWorldPartitionSubsystem>()}) {
				if (!mPendingSourceName.empty()) {
					Partition->RemoveStreamingSource(mPendingSourceName);
				}

				if (!mGraceSourceName.empty()) {
					Partition->RemoveStreamingSource(mGraceSourceName);
				}
			}
		}

		if (mPendingUsedLoadingScreen && World != nullptr) {
			if (Engine::UGameInstance* GameInstance{World->GetGameInstance()}) {
				if (Engine::ULoadingScreenSubsystem* Loading{GameInstance->GetSubsystem<Engine::ULoadingScreenSubsystem>()}) {
					Loading->HideLoadingImmediate();
				}
			}
		}

		mTeleportInProgress = false;
		mPendingElapsed = 0.0f;
		mCellsReadyElapsed = 0.0f;
		mArrivalSettleFrames = 0u;
		mPendingActor.Reset();
		mPendingTargetVolume.Reset();
		mPendingSourceName.clear();
		mGraceSourceName.clear();
		mGraceSourceRemaining = 0.0f;
		mPendingUsedLoadingScreen = false;
	}

}
