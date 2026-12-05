#include "Engine/APlayerController.h"
#include "Core/Input.h"
#include "Input/FPlayerGamepad.h"
#include "Core/Math/FVector2.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/ACameraActor.h"
#include "Engine/ACharacter.h"
#include "Engine/AHUD.h"
#include "Engine/APawn.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/APlayerStart.h"
#include "Engine/Component/UCameraComponent.h"
#include "Engine/FProject.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Engine {

	APlayerController::APlayerController() = default;

	APlayerController::~APlayerController() = default;

	void APlayerController::BeginPlay() {
		Engine::AActor::BeginPlay();

		if (Engine::UWorld* World{GetWorld()}) {
			if (mPlayerCameraManager.Get() == nullptr && (World->GetNetMode() != Engine::ENetMode::ListenServer || World->GetFirstPlayerController() == this)) {
				mPlayerCameraManager = World->GetPlayerCameraManager();
			}
		}
	}

	void APlayerController::Input(const Core::FInput& Input, float DeltaTime) {
		Engine::AActor::Input(Input, DeltaTime);

		if (mInputMode == Engine::EPlayerInputMode::UIOnly) {
			return;
		}

        const auto [PadIndex, Pad] = ReadPlayerGamepad(Input);
        const bool PadMenu = Input.IsGamepadButtonDown(PadIndex, Core::EGamepadButton::LeftShoulder, Core::EInputRoute::Game);
        if (Pad.Connected && !mShowMouseCursor && !PadMenu) {
            const float Step = std::isfinite(DeltaTime) ? std::clamp(DeltaTime, 0.0f, 0.1f) : 0.0f;
            AddYawInput(Pad.RightStick.x * 160.0f * Step);
            AddPitchInput(Pad.RightStick.y * 126.0f * Step);
        }
		if (mUseMouseLook && !mShowMouseCursor) {
			const FVector2 MouseDelta{Input.GetMouseDelta(Core::EInputRoute::Game)};

			if (std::fabs(MouseDelta.x) > 0.0001f) {
				AddYawInput(MouseDelta.x * mMouseLookSensitivity);
			}

			if (std::fabs(MouseDelta.y) > 0.0001f) {
				AddPitchInput(-MouseDelta.y * mMouseLookSensitivity);
			}
		}

		if (Engine::APawn* Pawn{GetPawn()}) {
			if (Pawn->HasBegunPlay() && !Pawn->IsPendingDestroy()) {
				Pawn->Input(Input, DeltaTime);
			}
		}
	}

	void APlayerController::EndPlay() {
		UnPossess();
		mPlayerCameraManager = {};
		mHUD = {};
		Engine::AActor::EndPlay();
	}

	bool APlayerController::Possess(Engine::APawn* InPawn) {
		if (InPawn == nullptr || InPawn->IsPendingDestroy()) {
			return false;
		}

		Engine::UWorld* World{GetWorld()};

		if (World != nullptr && InPawn->GetWorld() != World) {
			return false;
		}

		mPawn = InPawn;
		mControlRotation = FRotator{InPawn->GetActorTransform().mRotation};

		if (World != nullptr) {
			const bool StartingLocalPlayer{World->GetPlayState() == Engine::EWorldPlayState::Starting && mPlayerCameraManager.Get() != nullptr};
			if (World->GetNetMode() == Engine::ENetMode::DedicatedServer || (World->GetNetMode() == Engine::ENetMode::ListenServer && World->GetFirstPlayerController() != this && !StartingLocalPlayer)) {
				return true;
			}
			World->SetInputTarget(InPawn);
			ApplyPlayerViewDefaults(*InPawn);
		}

		// 빙의한 폰에 카메라 컴포넌트가 있으면 뷰 타깃으로 자동 연결
		for (const auto& Component : InPawn->GetComponents()) {
			if (Engine::UCameraComponent* Camera{CoreUObject::Cast<Engine::UCameraComponent>(Component.get())}) {
				if (World != nullptr) {
					World->SetActiveCamera(Camera);
				}

				SetViewTarget(InPawn);
				break;
			}
		}

		return true;
	}

	void APlayerController::UnPossess() {
		mPawn = {};
	}

	Engine::APawn* APlayerController::GetPawn() const {
		Engine::APawn* Pawn{CoreUObject::Cast<Engine::APawn>(mPawn.Get())};

		return Pawn != nullptr && !Pawn->IsPendingDestroy() ? Pawn : nullptr;
	}

	Engine::ACharacter* APlayerController::GetCharacter() const {
		return CoreUObject::Cast<Engine::ACharacter>(GetPawn());
	}

	const FRotator& APlayerController::GetControlRotation() const {
		return mControlRotation;
	}

	bool APlayerController::SetControlRotation(const FRotator& Rotation) {
		if (!std::isfinite(Rotation.pitch) || !std::isfinite(Rotation.yaw) || !std::isfinite(Rotation.roll)) {
			return false;
		}

		mControlRotation = Rotation;

		return true;
	}

	void APlayerController::AddYawInput(float ValueDegrees) {
		if (!std::isfinite(ValueDegrees)) {
			return;
		}

		mControlRotation.yaw += ValueDegrees;
	}

	void APlayerController::AddPitchInput(float ValueDegrees) {
		if (!std::isfinite(ValueDegrees)) {
			return;
		}

		mControlRotation.pitch = std::clamp(mControlRotation.pitch + ValueDegrees, -89.0f, 89.0f);
	}

	Engine::EPlayerInputMode APlayerController::GetInputMode() const {
		return mInputMode;
	}

	bool APlayerController::SetInputMode(Engine::EPlayerInputMode Mode) {
		mInputMode = Mode;

		return true;
	}

	bool APlayerController::ShouldShowMouseCursor() const {
		return mShowMouseCursor;
	}

	bool APlayerController::SetShowMouseCursor(bool ShowCursor) {
		mShowMouseCursor = ShowCursor;

		return true;
	}

	bool APlayerController::ShouldUseMouseLook() const {
		return mUseMouseLook;
	}

	bool APlayerController::SetUseMouseLook(bool UseMouseLook) {
		mUseMouseLook = UseMouseLook;

		return true;
	}

	float APlayerController::GetMouseLookSensitivity() const {
		return mMouseLookSensitivity;
	}

	bool APlayerController::SetMouseLookSensitivity(float Sensitivity) {
		if (!std::isfinite(Sensitivity) || Sensitivity < 0.0f) {
			return false;
		}

		mMouseLookSensitivity = Sensitivity;

		return true;
	}

	Engine::APlayerCameraManager* APlayerController::GetPlayerCameraManager() const {
		Engine::APlayerCameraManager* Manager{CoreUObject::Cast<Engine::APlayerCameraManager>(mPlayerCameraManager.Get())};

		if (Manager != nullptr && !Manager->IsPendingDestroy()) {
			return Manager;
		}

		Engine::UWorld* World{GetWorld()};

		return World != nullptr ? World->GetPlayerCameraManager() : nullptr;
	}

	void APlayerController::SetPlayerCameraManager(Engine::APlayerCameraManager* CameraManager) {
		mPlayerCameraManager = CameraManager;
	}

	Engine::AHUD* APlayerController::GetHUD() const {
		Engine::AHUD* Hud{CoreUObject::Cast<Engine::AHUD>(mHUD.Get())};

		return Hud != nullptr && !Hud->IsPendingDestroy() ? Hud : nullptr;
	}

	void APlayerController::SetHUD(Engine::AHUD* Hud) {
		mHUD = Hud;

		if (Hud != nullptr) {
			Hud->SetOwningPlayerController(this);
		}
	}

	bool APlayerController::SetViewTarget(Engine::AActor* NewViewTarget) {
		Engine::APlayerCameraManager* Manager{GetPlayerCameraManager()};

		return Manager != nullptr && Manager->SetViewTarget(NewViewTarget);
	}

	bool APlayerController::InitializeOwningClient() {
		auto* World{GetWorld()};
		if (World == nullptr || World->GetNetMode() != Engine::ENetMode::Client || World->GetFirstPlayerController() != this || mClientCamera.IsValid()) {
			return false;
		}
		const auto* Level{World->GetPersistentLevel()};
		if (Level == nullptr) {
			return false;
		}

		auto* Camera{CoreUObject::Cast<Engine::ACameraActor>(World->SpawnActor(Engine::ACameraActor::StaticClass()))};
		if (Camera == nullptr) {
			return false;
		}

		FVector Focus{};
		for (const auto& Actor : Level->GetActors()) {
			if (const auto* Start{CoreUObject::Cast<Engine::APlayerStart>(Actor.get())}) {
				Focus = Start->GetActorLocation();
				break;
			}
		}
		const FTransform View{Focus + FVector{-8.0f, 0.0f, 5.0f}, FQuat{FRotator{-28.0f, 0.0f, 0.0f}}, FVector{1.0f, 1.0f, 1.0f}};
		if (!Camera->SetActorTransform(View) || !World->SetInputTarget(nullptr) || !World->SetActiveCamera(Camera->GetCameraComponent())) {
			World->DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Camera));
			return false;
		}

		mClientCamera = Camera;
		return true;
	}

	bool APlayerController::ApplyReplicatedPawn(Engine::APawn* Pawn) {
		auto* World{GetWorld()};
		if (World == nullptr || World->GetNetMode() != Engine::ENetMode::Client || World->GetFirstPlayerController() != this || !mClientCamera.IsValid() || (Pawn != nullptr && Pawn->IsPendingDestroy()) || !World->SetInputTarget(Pawn)) {
			return false;
		}

		mPawn = Pawn;
		mClientMoveDirection = {};
		mClientPendingJump = false;
		mClientSprinting = false;
		mUseCharacterCamera = false;
		if (Pawn != nullptr && !mClientHasPossessedPawn) {
			SetControlRotation(FRotator{-18.0f, FRotator{Pawn->GetActorTransform().mRotation}.yaw, 0.0f});
			mClientHasPossessedPawn = true;
		}
		if (Pawn != nullptr) {
			ApplyPlayerViewDefaults(*Pawn);
		}
		auto* Character{GetCharacter()};
		auto* Camera{mUseCharacterCamera && Character != nullptr ? Character->GetFollowCamera() : mClientCamera->GetCameraComponent()};
		if (!World->SetActiveCamera(Camera)) {
			return false;
		}
		UpdateOwningClientCamera();
		return true;
	}

	const FVector& APlayerController::GetClientMoveDirection() const {
		return mClientMoveDirection;
	}

	bool APlayerController::ConsumeClientJumpInput() {
		return std::exchange(mClientPendingJump, false);
	}

	bool APlayerController::IsClientSprinting() const {
		return mClientSprinting;
	}

	void APlayerController::ApplyPlayerViewDefaults(const Engine::APawn& Pawn) {
		const auto* World{GetWorld()};
		const auto* Project{World != nullptr ? World->GetProject() : nullptr};
		const auto* Defaults{Project != nullptr ? Project->GetDefaultPlayerCharacter() : nullptr};
		const auto* Character{CoreUObject::Cast<Engine::ACharacter>(&Pawn)};
		if (Defaults == nullptr || Character == nullptr) {
			return;
		}

		SetUseMouseLook(Defaults->mMouseLook);
		mUseCharacterCamera = Character->GetFollowCamera() != nullptr;
		SetControlRotation(FRotator{-12.0f, Pawn.GetActorTransform().GetRotator().yaw, 0.0f});
	}

	void APlayerController::ProcessOwningClientInput(const Core::FInput& Input, float DeltaTime) {
		mClientMoveDirection = {};
		mClientSprinting = false;
		if (GetPawn() == nullptr || !Input.IsGameInputEnabled() || GetInputMode() == Engine::EPlayerInputMode::UIOnly) {
			mClientPendingJump = false;
			UpdateOwningClientCamera();
			return;
		}

        const auto [PadIndex, Pad] = ReadPlayerGamepad(Input);
        const bool PadMenu = Input.IsGamepadButtonDown(PadIndex, Core::EGamepadButton::LeftShoulder, Core::EInputRoute::Game);
        const float Step = std::isfinite(DeltaTime) ? std::clamp(DeltaTime, 0.0f, 0.1f) : 0.0f;
        if (Pad.Connected && !PadMenu) {
            SetControlRotation(FRotator{std::clamp(mControlRotation.pitch + Pad.RightStick.y * 126.0f * Step, -65.0f, 30.0f),
                std::remainder(mControlRotation.yaw + Pad.RightStick.x * 160.0f * Step, 360.0f), 0.0f});
        }
		if ((mUseCharacterCamera && ShouldUseMouseLook()) || Input.IsDown(Core::EKey::MouseRight, Core::EInputRoute::Game)) {
			const float ClientLookSensitivity{mUseCharacterCamera ? GetMouseLookSensitivity() : 0.2f};
			const auto Delta{Input.GetMouseDelta(Core::EInputRoute::Game)};
			const float Yaw{std::remainder(mControlRotation.yaw + Delta.x * ClientLookSensitivity, 360.0f)};
			const float Pitch{std::clamp(mControlRotation.pitch - Delta.y * ClientLookSensitivity, -65.0f, 30.0f)};
			SetControlRotation(FRotator{Pitch, Yaw, 0.0f});
		}

		const float Forward{static_cast<float>(Input.IsDown(Core::EKey::W, Core::EInputRoute::Game)) - static_cast<float>(Input.IsDown(Core::EKey::S, Core::EInputRoute::Game))};
		const float Right{static_cast<float>(Input.IsDown(Core::EKey::D, Core::EInputRoute::Game)) - static_cast<float>(Input.IsDown(Core::EKey::A, Core::EInputRoute::Game))};
		mClientMoveDirection = PadMenu ? FVector{} : FQuat{FRotator{0.0f, mControlRotation.yaw, 0.0f}}.RotateVector(FVector{Forward + Pad.LeftStick.y, Right + Pad.LeftStick.x, 0.0f}.ClampedLength(1.0f));
		mClientPendingJump |= !PadMenu && (Input.WasPressed(Core::EKey::Space, Core::EInputRoute::Game) || Input.WasGamepadButtonPressed(PadIndex, Core::EGamepadButton::South, Core::EInputRoute::Game));
		mClientSprinting = Input.IsDown(Core::EKey::Shift, Core::EInputRoute::Game) || Input.IsGamepadButtonDown(PadIndex, Core::EGamepadButton::RightShoulder, Core::EInputRoute::Game);
		UpdateOwningClientCamera();
	}

	void APlayerController::UpdateOwningClientCamera(const FVector& PresentationOffset) {
		const auto* Pawn{GetPawn()};
		auto* Camera{mClientCamera.Get()};
		if (Pawn == nullptr || Camera == nullptr || mUseCharacterCamera) {
			return;
		}

		const FQuat Rotation{mControlRotation};
		const FVector Focus{Pawn->GetActorLocation() + FVector{0.0f, 0.0f, 0.65f} + PresentationOffset};
		const FTransform View{Focus + Rotation.RotateVector(FVector{-5.0f, 0.0f, 0.0f}), Rotation, FVector{1.0f, 1.0f, 1.0f}};
		Camera->SetActorTransform(View);
	}

}
