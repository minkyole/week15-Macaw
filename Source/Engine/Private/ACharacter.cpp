#include "Engine/ACharacter.h"
#include "Core/Input.h"
#include "Core/Literals/UnitLiterals.h"
#include "Core/Math/FRotator.h"
#include "Core/Math/FTransform.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/APlayerController.h"
#include "Engine/Component/UCameraComponent.h"
#include "Engine/Component/UCapsuleComponent.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/Component/USkeletalMeshComponent.h"
#include "Engine/Component/USpringArmComponent.h"
#include "Engine/UWorld.h"
#include "PhysicsRuntime/CollisionTypes.h"

#include <cmath>

using namespace Core::Literals;

namespace Engine {

	namespace {
		float GetMovementInputYaw(const Engine::ACharacter& Character) {
			const auto* World{Character.GetWorld()};
			const auto* Controller{World != nullptr ? World->GetFirstPlayerController() : nullptr};
			const bool LocallyPossessed{Controller != nullptr && Controller->GetPawn() == &Character};
			if (LocallyPossessed && Controller->ShouldUseMouseLook()) {
				return Controller->GetControlRotation().yaw;
			}

			if (const auto* Boom{Character.GetCameraBoom()}; Boom != nullptr && Boom->ShouldUsePawnControlRotation()) {
				return Boom->GetControlRotation().yaw;
			}

			return LocallyPossessed ? Controller->GetControlRotation().yaw : FRotator{Character.GetActorTransform().mRotation}.yaw;
		}
	}

	ACharacter::ACharacter() = default;

	ACharacter::~ACharacter() = default;

	bool ACharacter::InitializeDefaultComponents() {
		if (!GetComponents().empty()) {
			return false;
		}

		std::unique_ptr<Engine::UCapsuleComponent> Capsule{CoreUObject::NewObject<Engine::UCapsuleComponent>()};
		Capsule->SetName("CapsuleComponent");
		Capsule->SetCapsuleSize(0.30_m, 0.90_m);
		Capsule->SetCollisionPreset(PhysicsRuntime::ECollisionPreset::BlockAll);
		Capsule->SetGenerateOverlapEvents(true);
		Engine::UCapsuleComponent* CapsulePtr{Capsule.get()};

		if (!AddComponent(std::move(Capsule))) {
			return false;
		}

		std::unique_ptr<Engine::USkeletalMeshComponent> Mesh{CoreUObject::NewObject<Engine::USkeletalMeshComponent>()};
		Mesh->SetName("CharacterMesh");
		Mesh->SetTransform(FTransform{FVector{0.0f, 0.0f, -0.90f}, FQuat{}, FVector{1.0f, 1.0f, 1.0f}});
		Mesh->SetCollisionPreset(PhysicsRuntime::ECollisionPreset::NoCollision);
		Mesh->SetGenerateOverlapEvents(false);
		Engine::USkeletalMeshComponent* MeshPtr{Mesh.get()};

		if (!AddComponent(std::move(Mesh))) {
			return false;
		}

		MeshPtr->SetAttachParent(CapsulePtr);
		mCharacterMesh = MeshPtr;

		std::unique_ptr<Engine::USpringArmComponent> CameraBoom{CoreUObject::NewObject<Engine::USpringArmComponent>()};
		CameraBoom->SetName("CameraBoom");
		CameraBoom->SetTargetArmLength(4.0f);
		CameraBoom->SetTargetOffset({0.0f, 0.0f, 0.5f});
		CameraBoom->SetDoCollisionTest(true);
		CameraBoom->SetUsePawnControlRotation(true);
		Engine::USpringArmComponent* CameraBoomPtr{CameraBoom.get()};

		if (!AddComponent(std::move(CameraBoom))) {
			return false;
		}

		CameraBoomPtr->SetAttachParent(CapsulePtr);
		mCameraBoom = CameraBoomPtr;

		std::unique_ptr<Engine::UCameraComponent> FollowCamera{CoreUObject::NewObject<Engine::UCameraComponent>()};
		FollowCamera->SetName("FollowCamera");
		FollowCamera->SetTransform(FTransform{FVector{-4.0f, 0.0f, 1.1f}, FQuat{FRotator{-12.0f, 0.0f, 0.0f}}, FVector{1.0f, 1.0f, 1.0f}});
		Engine::UCameraComponent* FollowCameraPtr{FollowCamera.get()};

		if (!AddComponent(std::move(FollowCamera))) {
			return false;
		}

		FollowCameraPtr->SetAttachParent(CameraBoomPtr);
		mFollowCamera = FollowCameraPtr;

		std::unique_ptr<Engine::UCharacterMovementComponent> Movement{CoreUObject::NewObject<Engine::UCharacterMovementComponent>()};
		Movement->SetName("CharacterMovement");
		Engine::UCharacterMovementComponent* MovementPtr{Movement.get()};

		if (!AddComponent(std::move(Movement))) {
			return false;
		}

		MovementPtr->SetUpdatedComponent(CapsulePtr);
		mCharacterMovement = MovementPtr;

		return true;
	}

	void ACharacter::Input(const Core::FInput& Input, float DeltaTime) {
		Engine::APawn::Input(Input, DeltaTime);

		float Forward{};
		float Right{};

		if (Input.IsDown(Core::EKey::W, Core::EInputRoute::Game)) {
			Forward += 1.0f;
		}

		if (Input.IsDown(Core::EKey::S, Core::EInputRoute::Game)) {
			Forward -= 1.0f;
		}

		if (Input.IsDown(Core::EKey::D, Core::EInputRoute::Game)) {
			Right += 1.0f;
		}

		if (Input.IsDown(Core::EKey::A, Core::EInputRoute::Game)) {
			Right -= 1.0f;
		}

		const FVector MoveInput{Forward, Right, 0.0f};
		if (MoveInput.LengthSquared() > 0.0f) {
			const FQuat ViewYaw{FRotator{0.0f, GetMovementInputYaw(*this), 0.0f}};
			AddMovementInput(ViewYaw.RotateVector(MoveInput));
		}

		if (Input.WasPressed(Core::EKey::Space, Core::EInputRoute::Game)) {
			Jump();
		}

		if (Input.WasReleased(Core::EKey::Space, Core::EInputRoute::Game)) {
			StopJumping();
		}
	}

	void ACharacter::EndPlay() {
		mPressedJump = false;
		Engine::APawn::EndPlay();
	}

	Engine::UCapsuleComponent* ACharacter::GetCapsuleComponent() const {
		for (const auto& Component : GetComponents()) {
			if (Engine::UCapsuleComponent* Capsule{CoreUObject::Cast<Engine::UCapsuleComponent>(Component.get())}) {
				return Capsule;
			}
		}

		return nullptr;
	}

	Engine::USkeletalMeshComponent* ACharacter::GetMesh() const {
		for (const auto& Component : GetComponents()) {
			if (Engine::USkeletalMeshComponent* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(Component.get())}) {
				return Mesh;
			}
		}

		return nullptr;
	}

	Engine::USpringArmComponent* ACharacter::GetCameraBoom() const {
		for (const auto& Component : GetComponents()) {
			if (Engine::USpringArmComponent* Boom{CoreUObject::Cast<Engine::USpringArmComponent>(Component.get())}) {
				return Boom;
			}
		}

		return nullptr;
	}

	Engine::UCameraComponent* ACharacter::GetFollowCamera() const {
		for (const auto& Component : GetComponents()) {
			if (Engine::UCameraComponent* Camera{CoreUObject::Cast<Engine::UCameraComponent>(Component.get())}) {
				return Camera;
			}
		}

		return nullptr;
	}

	Engine::UCharacterMovementComponent* ACharacter::GetCharacterMovement() const {
		for (const auto& Component : GetComponents()) {
			if (Engine::UCharacterMovementComponent* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Component.get())}) {
				return Movement;
			}
		}

		return nullptr;
	}

	void ACharacter::MoveForward(float Value) {
		if (!std::isfinite(Value) || std::fabs(Value) <= 0.0001f) {
			return;
		}

		const FRotator YawRotation{0.0f, FRotator{GetActorTransform().mRotation}.yaw, 0.0f};
		const FVector Forward{FQuat{YawRotation}.RotateVector(FVector{1.0f, 0.0f, 0.0f})};
		AddMovementInput(Forward, Value);
	}

	void ACharacter::MoveRight(float Value) {
		if (!std::isfinite(Value) || std::fabs(Value) <= 0.0001f) {
			return;
		}

		const FRotator YawRotation{0.0f, FRotator{GetActorTransform().mRotation}.yaw, 0.0f};
		const FVector Right{FQuat{YawRotation}.RotateVector(FVector{0.0f, 1.0f, 0.0f})};
		AddMovementInput(Right, Value);
	}

	void ACharacter::Jump() {
		if (!CanJump()) {
			return;
		}

		if (Engine::UCharacterMovementComponent* Movement{GetCharacterMovement()}) {
			if (Movement->DoJump()) {
				mPressedJump = true;
			}
		}
	}

	void ACharacter::StopJumping() {
		mPressedJump = false;
	}

	bool ACharacter::CanJump() const {
		const Engine::UCharacterMovementComponent* Movement{GetCharacterMovement()};

		return Movement != nullptr && Movement->IsMovingOnGround();
	}

	bool ACharacter::IsJumping() const {
		const Engine::UCharacterMovementComponent* Movement{GetCharacterMovement()};

		return mPressedJump && Movement != nullptr && Movement->IsFalling();
	}

}
