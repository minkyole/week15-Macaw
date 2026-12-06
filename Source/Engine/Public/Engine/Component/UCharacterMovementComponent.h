#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/Types.h"
#include "Engine/Component/UPawnMovementComponent.h"
#include "Engine/FCharacterMoveState.h"
#include "UCharacterMovementComponent.generated.h"

namespace Engine {

	// 캡슐 아래 바닥을 찾은 결과입니다. 거리는 캡슐 바닥에서 바닥면까지이며 m 단위입니다.
	struct FFindFloorResult {
		bool mBlockingHit{};
		bool mWalkableFloor{};
		bool mLineTrace{};
		float mFloorDist{};
		FVector mImpactPoint{};
		FVector mNormal{0.0f, 0.0f, 1.0f};
	};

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
		// 순찰 NPC 전용 턱 규칙: 스태틱 메시만 오르고, 올라선 뒤 더 높은 바닥에 닿아야 합니다. 턱 높이는 모두 MaxStepHeight입니다.
		void EnablePatrolStepRules();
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

		float GetWalkableFloorAngle() const;
		bool SetWalkableFloorAngle(float AngleDegrees);

		float GetMaxStepHeight() const;
		bool SetMaxStepHeight(float Height);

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
		void SimulateWalking(float DeltaTime, const FVector& InputVector);
		void SimulateFalling(float DeltaTime, const FVector& InputVector);
		void SimulateFlying(float DeltaTime, const FVector& InputVector);

		// 현재 위치에서 아래로 SweepDistance만큼 캡슐을 쓸어 바닥을 찾고, 가장자리에 걸리면 중심 라인 트레이스로 다시 확인
		Engine::FFindFloorResult FindFloor(float SweepDistance) const;
		bool IsWithinEdgeTolerance(const FVector& CapsuleLocation, const FVector& ImpactPoint) const;
		// 스윕이 모서리에 닿으면 접촉 법선이 기울어지므로, 닿은 점 바로 안쪽 면을 위에서 트레이스해 면 자체의 법선을 구함
		FVector FindSurfaceNormal(const FVector& CapsuleLocation, const FVector& ImpactPoint, const FVector& ContactNormal) const;
		// 걷기 불가 면에 막힌 수평 이동을 위로-앞으로-아래로 나눠 턱을 넘고, 실패하면 원위치로 되돌림
		bool StepUp(const FVector& Delta, const Engine::FHitResult& Hit, const FQuat& Rotation);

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

		// 걸을 수 있는 최대 경사각이며 도 단위입니다. 바꾸면 mWalkableFloorZ = cos(각도)로 함께 바뀝니다.
		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetWalkableFloorAngle, Setter = SetWalkableFloorAngle)
		float mWalkableFloorAngle{44.765f};

		// 걸으면서 넘을 수 있는 최대 턱 높이이며 m 단위입니다. 걷는 중에는 이 높이 안의 바닥에 내려 붙습니다.
		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetMaxStepHeight, Setter = SetMaxStepHeight)
		float mMaxStepHeight{0.45f};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = ShouldOrientRotationToMovement, Setter = SetOrientRotationToMovement)
		bool mOrientRotationToMovement{true};

		UPROPERTY(Edit, Serialize, Category = "Character Movement", Getter = GetRotationRateYaw, Setter = SetRotationRateYaw)
		float mRotationRateYaw{540.0f};

		FVector mWalkingFloorNormal{0.0f, 0.0f, 1.0f};
		FVector mActorWalkingInput{};
		bool mAllowActorRootMovement{};
		bool mPatrolStepRules{};
		float mMaxSprintSpeed{};
		bool mNetworkDriven{};
		bool mSprinting{};
	};

}
