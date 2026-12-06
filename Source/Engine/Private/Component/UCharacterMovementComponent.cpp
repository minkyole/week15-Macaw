#include "Engine/Component/UCharacterMovementComponent.h"
#include "Core/Literals/QuantityTypes.h"
#include "Core/Math/FQuat.h"
#include "Core/Math/FRotator.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/AActor.h"
#include "Engine/Collision/FHitResult.h"
#include "Engine/Component/UCapsuleComponent.h"
#include "Engine/Component/USceneComponent.h"
#include "Engine/Component/UStaticMeshComponent.h"
#include "Engine/UWorld.h"
#include "Engine/UWorldSettings.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Engine {

	namespace {
		constexpr float StandardGravityZ = 9.81f;
		constexpr float FloorProbeDistance = 0.08f;
		constexpr float FloorRecoveryLift{0.025f};
		constexpr float PatrolStepHeight{0.25f};

		FVector MakeFloorMoveDelta(const FVector& HorizontalDelta, const FVector& FloorNormal) {
			if (FloorNormal.z <= 0.0001f) {
				return HorizontalDelta;
			}

			return {HorizontalDelta.x, HorizontalDelta.y, -HorizontalDelta.Dot(FloorNormal) / FloorNormal.z};
		}

		float NormalizeDeltaAngleDegrees(float DeltaDegrees) {
			float Wrapped{std::fmod(DeltaDegrees + 180.0f, 360.0f)};

			if (Wrapped < 0.0f) {
				Wrapped += 360.0f;
			}

			return Wrapped - 180.0f;
		}
	}

	UCharacterMovementComponent::UCharacterMovementComponent() {
		GetPrimaryComponentTick().SetCanEverTick(true);
	}

	UCharacterMovementComponent::~UCharacterMovementComponent() = default;

	void UCharacterMovementComponent::BeginPlay() {
		Engine::UPawnMovementComponent::BeginPlay();

		if (mMovementMode == Engine::EMovementMode::None) {
			mMovementMode = Engine::EMovementMode::Walking;
		}
	}

	void UCharacterMovementComponent::Tick(float DeltaTime) {
		Engine::UWorld* World{GetWorld()};
		const Core::FTime FrameTime{Core::FTime::FromBase(DeltaTime)};

		if (mNetworkDriven || World == nullptr || (World->GetWorldType() != Engine::EWorldType::Game && World->GetWorldType() != Engine::EWorldType::PIE) || !HasBegunPlay() || ShouldSkipUpdate(FrameTime)) {
			return;
		}

		const FVector InputVector{ConsumeInputVector() + std::exchange(mActorWalkingInput, FVector{})};
		Engine::UWorld::FDispatchScope Scope{World};
		SimulateMove(DeltaTime, InputVector);
	}

	void UCharacterMovementComponent::SetNetworkDriven(bool Enabled) {
		mNetworkDriven = Enabled;
	}

	void UCharacterMovementComponent::SimulateNetworkMove(float DeltaTime, const FVector& InputVector) {
		Engine::UWorld* World{GetWorld()};
		if (World == nullptr) {
			return;
		}

		const auto* Settings{World->GetWorldSettings()};
		const float StepTime{Settings != nullptr ? DeltaTime * Settings->GetTimeDilation() : DeltaTime};
		if (ShouldSkipUpdate(Core::FTime::FromBase(StepTime))) {
			return;
		}

		Engine::UWorld::FDispatchScope Scope{World};
		AddInputVector(InputVector);
		SimulateMove(StepTime, ConsumeInputVector());
	}

	Engine::FCharacterMoveState UCharacterMovementComponent::GetMoveState() const {
		const auto* Updated{GetUpdatedComponent()};
		return {Updated != nullptr ? Updated->GetTransform() : FTransform{}, GetVelocity(), mWalkingFloorNormal, mMovementMode};
	}

	bool UCharacterMovementComponent::ApplyMoveState(const Engine::FCharacterMoveState& State) {
		auto* Updated{GetUpdatedComponent()};
		if (Updated == nullptr || !Updated->SetTransform(State.mTransform) || !SetVelocity(State.mVelocity)) {
			return false;
		}

		mMovementMode = State.mMovementMode;
		mWalkingFloorNormal = State.mFloorNormal;
		return true;
	}

	bool UCharacterMovementComponent::ApplyReplicatedMovement(const FVector& Velocity, Engine::EMovementMode Mode) {
		if (!SetVelocity(Velocity)) {
			return false;
		}

		mMovementMode = Mode;
		return true;
	}

	void UCharacterMovementComponent::SimulateMove(float DeltaTime, const FVector& InputVector) {
		switch (mMovementMode) {
			case Engine::EMovementMode::Walking:
				SimulateWalking(DeltaTime, InputVector);
				break;
			case Engine::EMovementMode::Falling:
				SimulateFalling(DeltaTime, InputVector);
				break;
			case Engine::EMovementMode::Flying:
				SimulateFlying(DeltaTime, InputVector);
				break;
			case Engine::EMovementMode::None:
			default:
				break;
		}
	}

	void UCharacterMovementComponent::EndPlay() {
		mNetworkDriven = false;
		mSprinting = false;
		StopMovementImmediately();
		Engine::UPawnMovementComponent::EndPlay();
	}

	void UCharacterMovementComponent::StopMovementImmediately() {
		Engine::UPawnMovementComponent::StopMovementImmediately();
		mActorWalkingInput = {};
	}

	void UCharacterMovementComponent::EnableActorRootMovement() {
		if (GetOwner() == nullptr) {
			mAllowActorRootMovement = true;
		}
	}

	bool UCharacterMovementComponent::CanUseUpdatedComponent(const Engine::USceneComponent& Component) const {
		const auto* Owner{GetOwner()};
		return Super::CanUseUpdatedComponent(Component)
			|| (mAllowActorRootMovement && Owner != nullptr && Owner->GetRootComponent() == &Component
				&& Component.IsA<Engine::UCapsuleComponent>());
	}

	void UCharacterMovementComponent::AddWalkingInput(const FVector& Input) {
		if (mAllowActorRootMovement && GetPawnOwner() == nullptr) {
			mActorWalkingInput += Input;
		} else {
			AddInputVector(Input);
		}
	}

	void UCharacterMovementComponent::ClearWalkingInput() {
		ConsumeInputVector();
		mActorWalkingInput = {};
	}

	Engine::EMovementMode UCharacterMovementComponent::GetMovementMode() const {
		return mMovementMode;
	}

	bool UCharacterMovementComponent::SetMovementMode(Engine::EMovementMode Mode) {
		mMovementMode = Mode;
		mWalkingFloorNormal = {0.0f, 0.0f, 1.0f};

		if (Mode == Engine::EMovementMode::None) {
			StopMovementImmediately();
		}

		return true;
	}

	bool UCharacterMovementComponent::IsMovingOnGround() const {
		return mMovementMode == Engine::EMovementMode::Walking;
	}

	bool UCharacterMovementComponent::IsFalling() const {
		return mMovementMode == Engine::EMovementMode::Falling;
	}

	bool UCharacterMovementComponent::IsFlying() const {
		return mMovementMode == Engine::EMovementMode::Flying;
	}

	bool UCharacterMovementComponent::DoJump() {
		if (!IsMovingOnGround()) {
			return false;
		}

		FVector Velocity{GetVelocity()};
		Velocity.z = mJumpZVelocity;

		if (!SetVelocity(Velocity)) {
			return false;
		}

		mMovementMode = Engine::EMovementMode::Falling;

		return true;
	}

	float UCharacterMovementComponent::GetMaxWalkSpeed() const {
		return mMaxWalkSpeed;
	}

	bool UCharacterMovementComponent::SetMaxSprintSpeed(float Speed) {
		if (!std::isfinite(Speed) || Speed < 0.0f) {
			return false;
		}

		mMaxSprintSpeed = Speed;
		return true;
	}

	void UCharacterMovementComponent::SetSprinting(bool Sprinting) {
		mSprinting = Sprinting;
	}

	float UCharacterMovementComponent::GetMaxGroundSpeed() const {
		return mSprinting ? std::max(mMaxWalkSpeed, mMaxSprintSpeed) : mMaxWalkSpeed;
	}

	bool UCharacterMovementComponent::SetMaxWalkSpeed(float Speed) {
		if (!std::isfinite(Speed) || Speed < 0.0f) {
			return false;
		}

		mMaxWalkSpeed = Speed;

		return true;
	}

	float UCharacterMovementComponent::GetMaxAcceleration() const {
		return mMaxAcceleration;
	}

	bool UCharacterMovementComponent::SetMaxAcceleration(float Acceleration) {
		if (!std::isfinite(Acceleration) || Acceleration < 0.0f) {
			return false;
		}

		mMaxAcceleration = Acceleration;

		return true;
	}

	float UCharacterMovementComponent::GetBrakingDecelerationWalking() const {
		return mBrakingDecelerationWalking;
	}

	bool UCharacterMovementComponent::SetBrakingDecelerationWalking(float Deceleration) {
		if (!std::isfinite(Deceleration) || Deceleration < 0.0f) {
			return false;
		}

		mBrakingDecelerationWalking = Deceleration;

		return true;
	}

	float UCharacterMovementComponent::GetJumpZVelocity() const {
		return mJumpZVelocity;
	}

	bool UCharacterMovementComponent::SetJumpZVelocity(float VelocityZ) {
		if (!std::isfinite(VelocityZ) || VelocityZ < 0.0f) {
			return false;
		}

		mJumpZVelocity = VelocityZ;

		return true;
	}

	float UCharacterMovementComponent::GetGravityScale() const {
		return mGravityScale;
	}

	bool UCharacterMovementComponent::SetGravityScale(float Scale) {
		if (!std::isfinite(Scale) || Scale < 0.0f) {
			return false;
		}

		mGravityScale = Scale;

		return true;
	}

	float UCharacterMovementComponent::GetAirControl() const {
		return mAirControl;
	}

	bool UCharacterMovementComponent::SetAirControl(float Control) {
		if (!std::isfinite(Control)) {
			return false;
		}

		mAirControl = std::clamp(Control, 0.0f, 1.0f);

		return true;
	}

	float UCharacterMovementComponent::GetWalkableFloorZ() const {
		return mWalkableFloorZ;
	}

	bool UCharacterMovementComponent::SetWalkableFloorZ(float FloorZ) {
		if (!std::isfinite(FloorZ)) {
			return false;
		}

		mWalkableFloorZ = std::clamp(FloorZ, 0.0f, 1.0f);

		return true;
	}

	bool UCharacterMovementComponent::ShouldOrientRotationToMovement() const {
		return mOrientRotationToMovement;
	}

	bool UCharacterMovementComponent::SetOrientRotationToMovement(bool Orient) {
		mOrientRotationToMovement = Orient;

		return true;
	}

	float UCharacterMovementComponent::GetRotationRateYaw() const {
		return mRotationRateYaw;
	}

	bool UCharacterMovementComponent::SetRotationRateYaw(float RateDegreesPerSecond) {
		if (!std::isfinite(RateDegreesPerSecond) || RateDegreesPerSecond < 0.0f) {
			return false;
		}

		mRotationRateYaw = RateDegreesPerSecond;

		return true;
	}

	FQuat UCharacterMovementComponent::ComputeNextRotation(const FQuat& CurrentRotation, const FVector& HorizontalVelocity, float DeltaTime) const {
		if (!mOrientRotationToMovement || HorizontalVelocity.LengthSquared() <= 0.0004f) {
			return CurrentRotation;
		}

		const FRotator CurrentRotator{CurrentRotation};
		const FRotator TargetRotator{HorizontalVelocity.Normalized().Rotation()};
		const float DeltaYaw{NormalizeDeltaAngleDegrees(TargetRotator.yaw - CurrentRotator.yaw)};
		const float MaxStep{mRotationRateYaw * DeltaTime};
		const float AppliedYaw{mRotationRateYaw > 0.0f ? std::clamp(DeltaYaw, -MaxStep, MaxStep) : DeltaYaw};

		return FQuat{FRotator{CurrentRotator.pitch, CurrentRotator.yaw + AppliedYaw, CurrentRotator.roll}};
	}

	bool UCharacterMovementComponent::TryPatrolStepUp(Engine::UCapsuleComponent& Capsule,
		const FVector& ForwardDelta, const FQuat& Rotation, const Engine::FHitResult& Obstacle) {
		const FVector BeforeStep{Capsule.GetTransform().mLocation};
		const float FootHeight{BeforeStep.z - Capsule.GetScaledCapsuleHalfHeight().GetBase()};
		const auto* StepSurface{CoreUObject::Cast<Engine::UStaticMeshComponent>(Obstacle.GetComponent())};
		if (StepSurface == nullptr || Obstacle.mStartPenetrating || ForwardDelta.IsNearlyZero()
			|| Obstacle.mImpactPoint.z > FootHeight + PatrolStepHeight) {
			return false;
		}

		Engine::FHitResult LiftHit{}, ForwardHit{}, LandingHit{};
		MoveUpdatedComponent({0.0f, 0.0f, PatrolStepHeight}, Rotation, true, &LiftHit);
		if (!LiftHit.mBlockingHit) {
			MoveUpdatedComponent(ForwardDelta, Rotation, true, &ForwardHit);
		}
		if (!LiftHit.mBlockingHit && !ForwardHit.mBlockingHit) {
			MoveUpdatedComponent({0.0f, 0.0f, -PatrolStepHeight - FloorProbeDistance}, Rotation, true, &LandingHit);
			const float Rise{Capsule.GetTransform().mLocation.z - BeforeStep.z};
			const bool OnWalkableFloor{LandingHit.mNormal.z >= mWalkableFloorZ};
			// The rounded capsule can touch the stair edge before reaching the flat tread.
			const bool OnStepEdge{LandingHit.GetComponent() == StepSurface && LandingHit.mNormal.z > 0.0f
				&& LandingHit.mImpactPoint.z <= FootHeight + PatrolStepHeight};
			if (LandingHit.mBlockingHit && !LandingHit.mStartPenetrating
				&& Rise > 0.0f && Rise <= PatrolStepHeight && (OnWalkableFloor || OnStepEdge)) {
				mWalkingFloorNormal = OnWalkableFloor ? LandingHit.mNormal : FVector{0.0f, 0.0f, 1.0f};
				return true;
			}
		}

		MoveUpdatedComponent(BeforeStep - Capsule.GetTransform().mLocation, Rotation, false);
		return false;
	}

	void UCharacterMovementComponent::SimulateWalking(float DeltaTime, const FVector& InputVector) {
		Engine::USceneComponent* Updated{GetUpdatedComponent()};

		if (Updated == nullptr) {
			return;
		}

		FVector HorizontalInput{InputVector.x, InputVector.y, 0.0f};
		const float InputLength{HorizontalInput.Length()};

		if (InputLength > 1.0f) {
			HorizontalInput = HorizontalInput / InputLength;
		}

		FVector Velocity{GetVelocity()};
		FVector HorizontalVelocity{Velocity.x, Velocity.y, 0.0f};

		if (HorizontalInput.LengthSquared() > 0.0001f) {
			const FVector DesiredVelocity{HorizontalInput * GetMaxGroundSpeed()};
			const FVector VelocityDelta{DesiredVelocity - HorizontalVelocity};
			const float MaxChange{mMaxAcceleration * DeltaTime};
			HorizontalVelocity += VelocityDelta.ClampedLength(MaxChange);
		} else {
			const float CurrentSpeed{HorizontalVelocity.Length()};
			const float NextSpeed{std::max(0.0f, CurrentSpeed - mBrakingDecelerationWalking * DeltaTime)};
			HorizontalVelocity = CurrentSpeed > 0.0001f ? HorizontalVelocity * (NextSpeed / CurrentSpeed) : FVector{};
		}

		HorizontalVelocity = HorizontalVelocity.ClampedLength(GetMaxGroundSpeed());
		Velocity.x = HorizontalVelocity.x;
		Velocity.y = HorizontalVelocity.y;
		Velocity.z = 0.0f;

		const FQuat NextRotation{ComputeNextRotation(Updated->GetTransform().mRotation, HorizontalVelocity, DeltaTime)};
		const FVector HorizontalDelta{HorizontalVelocity * DeltaTime};
		const bool FollowFloor{mGravityScale > 0.0f && GetUpdatedPrimitive() != nullptr};
		const FVector MoveDelta{FollowFloor ? MakeFloorMoveDelta(HorizontalDelta, mWalkingFloorNormal) : HorizontalDelta};
		const FVector StartLocation{Updated->GetTransform().mLocation};
		Engine::FHitResult MoveHit{};
		bool SteppedUp{};

		if (!MoveDelta.IsNearlyZero(0.00001f) || NextRotation != Updated->GetTransform().mRotation) {
			SafeMoveUpdatedComponent(MoveDelta, NextRotation, true, MoveHit);

			if (MoveHit.mBlockingHit) {
				if (FollowFloor && !MoveHit.mStartPenetrating && MoveHit.mNormal.z >= mWalkableFloorZ) {
					const FVector RemainingDelta{HorizontalDelta * (1.0f - std::clamp(MoveHit.mTime, 0.0f, 1.0f))};
					const FVector RampDelta{MakeFloorMoveDelta(RemainingDelta, MoveHit.mNormal)};
					Engine::FHitResult RampHit{};
					SafeMoveUpdatedComponent(RampDelta, NextRotation, true, RampHit);
					SlideAlongSurface(RampDelta, RampHit);
				} else {
					if (FollowFloor && mAllowActorRootMovement) {
						if (auto* Capsule{CoreUObject::Cast<Engine::UCapsuleComponent>(Updated)}) {
							const float RemainingFraction{1.0f - std::clamp(MoveHit.mTime, 0.0f, 1.0f)};
							SteppedUp = TryPatrolStepUp(*Capsule, HorizontalDelta * RemainingFraction,
								NextRotation, MoveHit);
						}
					}
					if (!SteppedUp) {
						SlideAlongSurface(MoveDelta, MoveHit);
					}
				}
			}
		}

		const FVector Displacement{Updated->GetTransform().mLocation - StartLocation};
		const bool BlockedByFloor{MoveHit.mBlockingHit && (MoveHit.mNormal.z >= mWalkableFloorZ || (MoveHit.mStartPenetrating && MoveDelta.z > 0.0f))};
		if (FollowFloor && BlockedByFloor && !HorizontalDelta.IsNearlyZero() && Displacement.x * Displacement.x + Displacement.y * Displacement.y < 0.000001f) {
			const float HeightBeforeLift{Updated->GetTransform().mLocation.z};
			Engine::FHitResult LiftHit{};
			SafeMoveUpdatedComponent({0.0f, 0.0f, FloorRecoveryLift}, NextRotation, true, LiftHit);

			if (Updated->GetTransform().mLocation.z > HeightBeforeLift + 0.01f) {
				const FVector RetryDelta{MakeFloorMoveDelta(HorizontalDelta, mWalkingFloorNormal)};
				Engine::FHitResult RetryHit{};
				SafeMoveUpdatedComponent(RetryDelta, NextRotation, true, RetryHit);
				SlideAlongSurface(RetryDelta, RetryHit);
			}
		}

		// 보행 중 바닥 유지 여부를 하향 스윕으로 확인해 낭떠러지에서 낙하로 전환
		if (FollowFloor && !SteppedUp) {
			const float ProbeDistance{std::max(FloorProbeDistance, std::abs(MoveDelta.z) + 0.03f)};
			Engine::FHitResult FloorHit{};
			SafeMoveUpdatedComponent(FVector{0.0f, 0.0f, -ProbeDistance}, NextRotation, true, FloorHit);

			if (!FloorHit.mBlockingHit || FloorHit.mNormal.z < mWalkableFloorZ) {
				SetMovementMode(Engine::EMovementMode::Falling);
			} else {
				mWalkingFloorNormal = FloorHit.mNormal;
			}
		}

		SetVelocity(Velocity);
	}

	void UCharacterMovementComponent::SimulateFalling(float DeltaTime, const FVector& InputVector) {
		Engine::USceneComponent* Updated{GetUpdatedComponent()};

		if (Updated == nullptr) {
			return;
		}

		FVector HorizontalInput{InputVector.x, InputVector.y, 0.0f};
		const float InputLength{HorizontalInput.Length()};

		if (InputLength > 1.0f) {
			HorizontalInput = HorizontalInput / InputLength;
		}

		FVector Velocity{GetVelocity()};
		FVector HorizontalVelocity{Velocity.x, Velocity.y, 0.0f};

		if (HorizontalInput.LengthSquared() > 0.0001f && mAirControl > 0.0f) {
			const FVector DesiredVelocity{HorizontalInput * GetMaxGroundSpeed()};
			const FVector VelocityDelta{DesiredVelocity - HorizontalVelocity};
			const float MaxChange{mMaxAcceleration * mAirControl * DeltaTime};
			HorizontalVelocity += VelocityDelta.ClampedLength(MaxChange);
			HorizontalVelocity = HorizontalVelocity.ClampedLength(GetMaxGroundSpeed());
		}

		const float WorldGravityZ{GetWorld() != nullptr ? GetWorld()->GetGravityZ() : -StandardGravityZ};
		Velocity.x = HorizontalVelocity.x;
		Velocity.y = HorizontalVelocity.y;
		Velocity.z += WorldGravityZ * mGravityScale * DeltaTime;

		const FQuat NextRotation{ComputeNextRotation(Updated->GetTransform().mRotation, HorizontalVelocity, DeltaTime)};
		const FVector MoveDelta{Velocity * DeltaTime};
		Engine::FHitResult Hit{};
		SafeMoveUpdatedComponent(MoveDelta, NextRotation, true, Hit);

		if (Hit.mBlockingHit) {
			if (Hit.mNormal.z >= mWalkableFloorZ && Velocity.z <= 0.0f) {
				Velocity.z = 0.0f;
				mMovementMode = Engine::EMovementMode::Walking;
				mWalkingFloorNormal = Hit.mNormal;
			} else {
				if (Hit.mNormal.z < -0.5f && Velocity.z > 0.0f) {
					Velocity.z = 0.0f;
				}

				Engine::FHitResult SlideHit{};
				SlideAlongSurface(MoveDelta, Hit, &SlideHit);

				if (SlideHit.mBlockingHit && SlideHit.mNormal.z >= mWalkableFloorZ && Velocity.z <= 0.0f) {
					Velocity.z = 0.0f;
					mMovementMode = Engine::EMovementMode::Walking;
					mWalkingFloorNormal = SlideHit.mNormal;
				}
			}
		}

		SetVelocity(Velocity);
	}

	void UCharacterMovementComponent::SimulateFlying(float DeltaTime, const FVector& InputVector) {
		Engine::USceneComponent* Updated{GetUpdatedComponent()};

		if (Updated == nullptr) {
			return;
		}

		FVector ClampedInput{InputVector};
		const float InputLength{ClampedInput.Length()};

		if (InputLength > 1.0f) {
			ClampedInput = ClampedInput / InputLength;
		}

		FVector Velocity{GetVelocity()};

		if (ClampedInput.LengthSquared() > 0.0001f) {
			const FVector DesiredVelocity{ClampedInput * mMaxWalkSpeed};
			Velocity += (DesiredVelocity - Velocity).ClampedLength(mMaxAcceleration * DeltaTime);
		} else {
			const float CurrentSpeed{Velocity.Length()};
			const float NextSpeed{std::max(0.0f, CurrentSpeed - mBrakingDecelerationWalking * DeltaTime)};
			Velocity = CurrentSpeed > 0.0001f ? Velocity * (NextSpeed / CurrentSpeed) : FVector{};
		}

		Velocity = Velocity.ClampedLength(mMaxWalkSpeed);

		const FVector HorizontalVelocity{Velocity.x, Velocity.y, 0.0f};
		const FQuat NextRotation{ComputeNextRotation(Updated->GetTransform().mRotation, HorizontalVelocity, DeltaTime)};
		const FVector MoveDelta{Velocity * DeltaTime};
		Engine::FHitResult Hit{};

		if (!MoveDelta.IsNearlyZero(0.00001f) || NextRotation != Updated->GetTransform().mRotation) {
			SafeMoveUpdatedComponent(MoveDelta, NextRotation, true, Hit);

			if (Hit.mBlockingHit) {
				SlideAlongSurface(MoveDelta, Hit);
			}
		}

		SetVelocity(Velocity);
	}

}
