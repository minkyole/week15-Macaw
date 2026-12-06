#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/Types.h"
#include "Engine/Component/UPawnMovementComponent.h"
#include "Engine/FCharacterMoveState.h"
#include "UCharacterMovementComponent.generated.h"

namespace Engine {
	class UCapsuleComponent;

	// 지면 보행, 낙하, 점프, 비행을 처리하는 캐릭터 이동 컴포넌트
	UCLASS()
	class UCharacterMovementComponent : public Engine::UPawnMovementComponent {
		GENERATED_BODY()

	public:
		UCharacterMovementComponent();
		~UCharacterMovementComponent() override;

	public:
		void BeginPlay() override;
		void Tick(float DeltaTime) override;
		void EndPlay() override;
		void StopMovementImmediately() override;

		void EnableActorRootMovement();
		void AddWalkingInput(const FVector& Input);
		void ClearWalkingInput();

		void SetNetworkDriven(bool Enabled);
		void SimulateNetworkMove(float DeltaTime, const FVector& InputVector);
		Engine::FCharacterMoveState GetMoveState() const;
		bool ApplyMoveState(const Engine::FCharacterMoveState& State);
		bool ApplyReplicatedMovement(const FVector& Velocity, Engine::EMovementMode Mode);

		Engine::EMovementMode GetMovementMode() const;
		bool SetMovementMode(Engine::EMovementMode Mode);

		bool IsMovingOnGround() const;
		bool IsFalling() const;
		bool IsFlying() const;

		// 지면 상태에서 수직 점프 속도 적용
		bool DoJump();

		float GetMaxWalkSpeed() const;
		bool SetMaxWalkSpeed(float Speed);
		bool SetMaxSprintSpeed(float Speed);
		void SetSprinting(bool Sprinting);

		float GetMaxAcceleration() const;
		bool SetMaxAcceleration(float Acceleration);

		float GetBrakingDecelerationWalking() const;
		bool SetBrakingDecelerationWalking(float Deceleration);

		float GetJumpZVelocity() const;
		bool SetJumpZVelocity(float VelocityZ);

		float GetGravityScale() const;
		bool SetGravityScale(float Scale);

		float GetAirControl() const;
		bool SetAirControl(float Control);

		float GetWalkableFloorZ() const;
		bool SetWalkableFloorZ(float FloorZ);

		bool ShouldOrientRotationToMovement() const;
		bool SetOrientRotationToMovement(bool Orient);

		float GetRotationRateYaw() const;
		bool SetRotationRateYaw(float RateDegreesPerSecond);

	protected:
		bool CanUseUpdatedComponent(const Engine::USceneComponent& Component) const override;

	private:
		float GetMaxGroundSpeed() const;
		void SimulateMove(float DeltaTime, const FVector& InputVector);
		FQuat ComputeNextRotation(const FQuat& CurrentRotation, const FVector& HorizontalVelocity, float DeltaTime) const;
		bool TryPatrolStepUp(Engine::UCapsuleComponent& Capsule, const FVector& ForwardDelta,
			const FQuat& Rotation, const Engine::FHitResult& Obstacle);
		void SimulateWalking(float DeltaTime, const FVector& InputVector);
		void SimulateFalling(float DeltaTime, const FVector& InputVector);
		void SimulateFlying(float DeltaTime, const FVector& InputVector);

	private:
		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetMovementMode, Setter = SetMovementMode)
		Engine::EMovementMode mMovementMode{Engine::EMovementMode::Walking};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetMaxWalkSpeed, Setter = SetMaxWalkSpeed)
		float mMaxWalkSpeed{6.0f};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetMaxAcceleration, Setter = SetMaxAcceleration)
		float mMaxAcceleration{20.0f};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetBrakingDecelerationWalking, Setter = SetBrakingDecelerationWalking)
		float mBrakingDecelerationWalking{20.0f};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetJumpZVelocity, Setter = SetJumpZVelocity)
		float mJumpZVelocity{5.5f};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetGravityScale, Setter = SetGravityScale)
		float mGravityScale{1.0f};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetAirControl, Setter = SetAirControl)
		float mAirControl{0.35f};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetWalkableFloorZ, Setter = SetWalkableFloorZ)
		float mWalkableFloorZ{0.71f};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = ShouldOrientRotationToMovement, Setter = SetOrientRotationToMovement)
		bool mOrientRotationToMovement{true};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetRotationRateYaw, Setter = SetRotationRateYaw)
		float mRotationRateYaw{540.0f};

		FVector mWalkingFloorNormal{0.0f, 0.0f, 1.0f};
		FVector mActorWalkingInput{};
		bool mAllowActorRootMovement{};
		float mMaxSprintSpeed{};
		bool mNetworkDriven{};
		bool mSprinting{};
	};

}
