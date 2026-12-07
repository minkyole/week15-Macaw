#include "Engine/AGameMode.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/FReflectionRegistry.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/ACharacter.h"
#include "Engine/AHUD.h"
#include "Engine/APawn.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/APlayerController.h"
#include "Engine/APlayerStart.h"
#include "Engine/UGameInstance.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"

#include <optional>

namespace Engine {

	namespace {
		const CoreUObject::UClass* FindActorClassByName(const Core::FString& ClassName, const CoreUObject::UClass* ExpectedBase) {
			if (ClassName.empty() || ExpectedBase == nullptr) {
				return nullptr;
			}

			const CoreUObject::UClass* Class{CoreUObject::FReflectionRegistry::FindClass(ClassName)};

			if (Class == nullptr && ClassName.find("::") == Core::FString::npos) {
				Class = CoreUObject::FReflectionRegistry::FindClass("Engine::" + ClassName);
			}

			if (Class == nullptr || !Class->CanCreate() || !Class->IsChildOf(ExpectedBase)) {
				return nullptr;
			}

			return Class;
		}

		bool IsPlayerStartOccupied(const Engine::ULevel& Level, const FVector& Location,
			const Engine::APlayerController* IgnoredController = nullptr) {
			for (const auto& Actor : Level.GetActors()) {
				const Engine::APlayerController* Controller{CoreUObject::Cast<Engine::APlayerController>(Actor.get())};
				const Engine::APawn* Pawn{Controller != nullptr && Controller != IgnoredController ? Controller->GetPawn() : nullptr};
				if (Pawn != nullptr && (Pawn->GetActorLocation() - Location).LengthSquared() < 4.0f) {
					return true;
				}
			}

			return false;
		}

		std::optional<FTransform> FindServerSpawn(const Engine::ULevel& Level, const Engine::APlayerStart* PreferredStart) {
			FTransform Transform{};
			Transform.mLocation.z = 2.0f;
			if (PreferredStart != nullptr) {
				Transform = PreferredStart->GetActorTransform();
			}
			if (!IsPlayerStartOccupied(Level, Transform.mLocation)) {
				return Transform;
			}

			for (const auto& Actor : Level.GetActors()) {
				const Engine::APlayerStart* Start{CoreUObject::Cast<Engine::APlayerStart>(Actor.get())};
				if (Start != nullptr && !Start->IsPendingDestroy() && !IsPlayerStartOccupied(Level, Start->GetActorLocation())) {
					return Start->GetActorTransform();
				}
			}

			for (int Attempt{}; Attempt < 32; ++Attempt) {
				Transform.mLocation.x += 2.0f;
				if (!IsPlayerStartOccupied(Level, Transform.mLocation)) {
					return Transform;
				}
			}
			return std::nullopt;
		}
	}

	AGameMode::AGameMode() = default;

	AGameMode::~AGameMode() = default;

	void AGameMode::InitGame(const Core::FString& IncomingPlayerStartTag) {
		Engine::UWorld* World{GetWorld()};

		if (World == nullptr || World->GetNetMode() == Engine::ENetMode::DedicatedServer) {
			return;
		}

		Engine::APlayerController* Controller{EnsurePlayerController()};

		if (Controller == nullptr) {
			return;
		}

		Controller->SetPlayerCameraManager(World->GetPlayerCameraManager());

		Engine::AHUD* Hud{EnsureHUD(Controller)};

		if (Hud != nullptr) {
			Controller->SetHUD(Hud);
		}

		RestartPlayer(Controller, IncomingPlayerStartTag);
	}

	bool AGameMode::PreLogin(Core::FString& Error) const {
		if (!CanAcceptNetworkPlayer()) {
			Error = "The server world is not accepting players.";
			return false;
		}
		return true;
	}

	Engine::APlayerController* AGameMode::Login() {
		return CanAcceptNetworkPlayer() ? SpawnPlayerController() : nullptr;
	}

	bool AGameMode::PostLogin(Engine::APlayerController* Controller) {
		return CanAcceptNetworkPlayer() && HandleStartingNewPlayer(Controller);
	}

	bool AGameMode::HandleStartingNewPlayer(Engine::APlayerController* Controller) {
		if (Controller == nullptr || Controller->GetWorld() != GetWorld() || Controller->IsPendingDestroy()) {
			return false;
		}
		return Controller->GetPawn() != nullptr || RestartPlayer(Controller, {});
	}

	void AGameMode::Logout(Engine::APlayerController* Controller) {
		Engine::UWorld* World{GetWorld()};
		if (World == nullptr || Controller == nullptr || Controller->GetWorld() != World || Controller->IsPendingDestroy()) {
			return;
		}

		Engine::APawn* Pawn{Controller->GetPawn()};
		Controller->UnPossess();
		if (Pawn != nullptr) {
			World->DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Pawn));
		}
		World->DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Controller));
	}

	Engine::APlayerStart* AGameMode::ChoosePlayerStart(const Core::FString& IncomingPlayerStartTag) const {
		Engine::UWorld* World{GetWorld()};

		if (World == nullptr || World->GetPersistentLevel() == nullptr) {
			return nullptr;
		}

		Core::FString EffectiveTag{IncomingPlayerStartTag};

		if (EffectiveTag.empty()) {
			if (const Engine::UGameInstance* GameInstance{GetGameInstance()}) {
				EffectiveTag = GameInstance->GetPlayerStartTagOverride();
			}
		}

		Engine::APlayerStart* FirstStart{};
		Engine::APlayerStart* MatchedStart{};

		for (const auto& Actor : World->GetPersistentLevel()->GetActors()) {
			Engine::APlayerStart* Start{CoreUObject::Cast<Engine::APlayerStart>(Actor.get())};

			if (Start == nullptr || Start->IsPendingDestroy() || !Start->IsEnabledForNetMode(World->GetNetMode())) {
				continue;
			}

			if (FirstStart == nullptr) {
				FirstStart = Start;
			}

			if (!EffectiveTag.empty() && Start->GetPlayerStartTag() == EffectiveTag) {
				MatchedStart = Start;
				break;
			}
		}

		return MatchedStart != nullptr ? MatchedStart : FirstStart;
	}

	Engine::APawn* AGameMode::SpawnDefaultPawnAtTransform(const FTransform& SpawnTransform) {
		Engine::UWorld* World{GetWorld()};

		if (World == nullptr || World->GetPersistentLevel() == nullptr) {
			return nullptr;
		}

		const Core::FString ClassName{ResolvePawnClassName()};
		const CoreUObject::UClass* PawnClass{FindActorClassByName(ClassName, Engine::APawn::StaticClass())};

		if (PawnClass == nullptr) {
			return nullptr;
		}

		std::unique_ptr<CoreUObject::UObject> Object{PawnClass->CreateInstance()};
		Engine::APawn* RawPawn{CoreUObject::Cast<Engine::APawn>(Object.get())};

		if (RawPawn == nullptr) {
			return nullptr;
		}

		std::unique_ptr<Engine::AActor> Actor{static_cast<Engine::AActor*>(Object.release())};
		Actor->SetName(PawnClass->GetName());
		Actor->InitializeDefaultComponents();
		Actor->SetActorTransform(SpawnTransform);

		if (!World->GetPersistentLevel()->AddActor(std::move(Actor))) {
			return nullptr;
		}
		if (auto* Character{CoreUObject::Cast<Engine::ACharacter>(RawPawn)}; Character != nullptr && !Character->ApplyPlayerDefaults()) {
			World->DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(RawPawn));
			return nullptr;
		}

		if (Engine::UGameInstance* GameInstance{GetGameInstance()}) {
			if (GameInstance->GetSelectedPlayerPawnClassName().empty()) {
				GameInstance->SetSelectedPlayerPawnClassName(PawnClass->GetName());
			}
		}

		return RawPawn;
	}

	bool AGameMode::RestartPlayer(Engine::APlayerController* Controller, const Core::FString& IncomingPlayerStartTag) {
		Engine::UWorld* World{GetWorld()};

		if (World == nullptr || Controller == nullptr || World->GetPersistentLevel() == nullptr) {
			return false;
		}

		if (World->GetNetMode() == Engine::ENetMode::DedicatedServer || World->GetNetMode() == Engine::ENetMode::ListenServer) {
			const Engine::ULevel& Level{*World->GetPersistentLevel()};
			std::optional<FTransform> ServerSpawn{};
			if (mServerSpawnPoints.empty()) {
				ServerSpawn = FindServerSpawn(Level, ChoosePlayerStart(IncomingPlayerStartTag));
			} else {
				for (const FTransform& Point : mServerSpawnPoints) {
					if (!IsPlayerStartOccupied(Level, Point.mLocation, Controller)) {
						ServerSpawn = Point;
						break;
					}
				}
			}
			if (!ServerSpawn.has_value()) {
				return false;
			}

			const auto PreviousPawn{CoreUObject::MakeObjectRef<Engine::AActor>(Controller->GetPawn())};
			Engine::APawn* Pawn{SpawnDefaultPawnAtTransform(*ServerSpawn)};
			if (Pawn == nullptr) {
				return false;
			}
			if (!Controller->Possess(Pawn)) {
				World->DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Pawn));
				return false;
			}
			if (PreviousPawn.Get() != nullptr && PreviousPawn.Get() != Pawn) {
				World->DestroyActor(PreviousPawn);
			}
			return true;
		}

		Engine::APlayerStart* StartSpot{ChoosePlayerStart(IncomingPlayerStartTag)};
		const FTransform SpawnTransform{StartSpot != nullptr ? StartSpot->GetActorTransform() : FTransform{}};

		// 레벨에 이미 배치된 폰이 있으면 재사용하고 없으면 기본 폰 스폰
		Engine::APawn* Pawn{CoreUObject::Cast<Engine::APawn>(World->GetInputTarget())};

		if (Pawn == nullptr) {
			for (const auto& Actor : World->GetPersistentLevel()->GetActors()) {
				Engine::APawn* Candidate{CoreUObject::Cast<Engine::APawn>(Actor.get())};

				// 자동 빙의가 명시적으로 켜진 폰만 플레이어 폰으로 재사용
				if (Candidate != nullptr && !Candidate->IsPendingDestroy() && Candidate->ShouldAutoPossessPlayer()) {
					Pawn = Candidate;
					break;
				}
			}
		}

		if (Pawn == nullptr) {
			Pawn = SpawnDefaultPawnAtTransform(SpawnTransform);
		} else if (StartSpot != nullptr) {
			FTransform TargetTransform{SpawnTransform};
			TargetTransform.mScale = Pawn->GetActorTransform().mScale;
			Pawn->SetActorTransform(TargetTransform);
		}

		if (Pawn == nullptr) {
			return false;
		}

		if (Engine::UGameInstance* GameInstance{GetGameInstance()}) {
			if (GameInstance->GetSelectedPlayerPawnClassName().empty()) {
				GameInstance->SetSelectedPlayerPawnClassName(Pawn->GetClass()->GetName());
			}
		}

		return Controller->Possess(Pawn);
	}

	bool AGameMode::SetServerSpawnPoints(Core::TArray<FTransform> SpawnPoints) {
		if (SpawnPoints.empty()) {
			return false;
		}
		for (const FTransform& Point : SpawnPoints) {
			if (!Point.IsValid()) {
				return false;
			}
		}
		mServerSpawnPoints = std::move(SpawnPoints);
		return true;
	}

	const Core::FString& AGameMode::GetDefaultPawnClassName() const {
		return mDefaultPawnClassName;
	}

	bool AGameMode::SetDefaultPawnClassName(const Core::FString& ClassName) {
		if (ClassName.find('\0') != Core::FString::npos) {
			return false;
		}

		mDefaultPawnClassName = ClassName;

		return true;
	}

	const Core::FString& AGameMode::GetPlayerControllerClassName() const {
		return mPlayerControllerClassName;
	}

	bool AGameMode::SetPlayerControllerClassName(const Core::FString& ClassName) {
		if (ClassName.find('\0') != Core::FString::npos) {
			return false;
		}

		mPlayerControllerClassName = ClassName;

		return true;
	}

	const Core::FString& AGameMode::GetHUDClassName() const {
		return mHUDClassName;
	}

	bool AGameMode::SetHUDClassName(const Core::FString& ClassName) {
		if (ClassName.find('\0') != Core::FString::npos) {
			return false;
		}

		mHUDClassName = ClassName;

		return true;
	}

	bool AGameMode::ShouldRespectGameInstancePawnSelection() const {
		return mRespectGameInstancePawnSelection;
	}

	bool AGameMode::SetRespectGameInstancePawnSelection(bool RespectSelection) {
		mRespectGameInstancePawnSelection = RespectSelection;

		return true;
	}

	Core::FString AGameMode::ResolvePawnClassName() const {
		if (mRespectGameInstancePawnSelection) {
			if (const Engine::UGameInstance* GameInstance{GetGameInstance()}) {
				if (!GameInstance->GetSelectedPlayerPawnClassName().empty()) {
					return GameInstance->GetSelectedPlayerPawnClassName();
				}
			}
		}

		return mDefaultPawnClassName;
	}

	Engine::APlayerController* AGameMode::EnsurePlayerController() {
		Engine::UWorld* World{GetWorld()};

		if (World == nullptr || World->GetPersistentLevel() == nullptr) {
			return nullptr;
		}

		for (const auto& Actor : World->GetPersistentLevel()->GetActors()) {
			Engine::APlayerController* Existing{CoreUObject::Cast<Engine::APlayerController>(Actor.get())};

			if (Existing != nullptr && !Existing->IsPendingDestroy()) {
				return Existing;
			}
		}

		return SpawnPlayerController();
	}

	bool AGameMode::CanAcceptNetworkPlayer() const {
		const Engine::UWorld* World{GetWorld()};
		return World != nullptr && World->GetPersistentLevel() != nullptr && (World->GetNetMode() == Engine::ENetMode::DedicatedServer || World->GetNetMode() == Engine::ENetMode::ListenServer) && World->GetPlayState() == Engine::EWorldPlayState::Playing;
	}

	Engine::APlayerController* AGameMode::SpawnPlayerController() {
		Engine::UWorld* World{GetWorld()};
		if (World == nullptr || World->GetPersistentLevel() == nullptr) {
			return nullptr;
		}

		const CoreUObject::UClass* ControllerClass{FindActorClassByName(mPlayerControllerClassName, Engine::APlayerController::StaticClass())};

		if (ControllerClass == nullptr) {
			ControllerClass = Engine::APlayerController::StaticClass();
		}

		std::unique_ptr<CoreUObject::UObject> Object{ControllerClass->CreateInstance()};
		Engine::APlayerController* RawController{CoreUObject::Cast<Engine::APlayerController>(Object.get())};

		if (RawController == nullptr) {
			return nullptr;
		}

		std::unique_ptr<Engine::AActor> Actor{static_cast<Engine::AActor*>(Object.release())};
		Actor->SetName(ControllerClass->GetName());
		Actor->InitializeDefaultComponents();

		if (!World->GetPersistentLevel()->AddActor(std::move(Actor))) {
			return nullptr;
		}

		return RawController;
	}

	Engine::AHUD* AGameMode::EnsureHUD(Engine::APlayerController* Controller) {
		Engine::UWorld* World{GetWorld()};

		if (World == nullptr || World->GetPersistentLevel() == nullptr) {
			return nullptr;
		}

		for (const auto& Actor : World->GetPersistentLevel()->GetActors()) {
			Engine::AHUD* Existing{CoreUObject::Cast<Engine::AHUD>(Actor.get())};

			if (Existing != nullptr && !Existing->IsPendingDestroy()) {
				Existing->SetOwningPlayerController(Controller);

				return Existing;
			}
		}

		const CoreUObject::UClass* HudClass{FindActorClassByName(mHUDClassName, Engine::AHUD::StaticClass())};

		if (HudClass == nullptr) {
			HudClass = Engine::AHUD::StaticClass();
		}

		std::unique_ptr<CoreUObject::UObject> Object{HudClass->CreateInstance()};
		Engine::AHUD* RawHud{CoreUObject::Cast<Engine::AHUD>(Object.get())};

		if (RawHud == nullptr) {
			return nullptr;
		}

		std::unique_ptr<Engine::AActor> Actor{static_cast<Engine::AActor*>(Object.release())};
		Actor->SetName(HudClass->GetName());
		Actor->InitializeDefaultComponents();

		if (!World->GetPersistentLevel()->AddActor(std::move(Actor))) {
			return nullptr;
		}

		RawHud->SetOwningPlayerController(Controller);

		return RawHud;
	}

}
