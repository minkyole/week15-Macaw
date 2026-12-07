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
#include "Engine/Navigation/ARecastNavMesh.h"
#include "Engine/Navigation/UNavigationSystem.h"
#include "Engine/UWorld.h"
#include "Engine/UWorldSettings.h"
#include "PhysicsRuntime/FPhysicsScene.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Engine {

	namespace {
		constexpr float StandardGravityZ = 9.81f;
		constexpr float FloorRecoveryLift{0.025f};
		constexpr float PatrolStepHeight{0.25f};
		// 언리얼 MAX_FLOOR_DIST 2.4 cm, SWEEP_EDGE_REJECT_DISTANCE 0.15 cm를 m로 옮긴 값입니다.
		constexpr float MaxFloorDistance{0.024f};
		constexpr float SweepEdgeRejectDistance{0.0015f};
		// 스윕은 막힌 면에서 1 cm 물러나 멈추므로 바닥과 이 거리보다 멀 때만 내려 붙입니다.
		constexpr float FloorSnapThreshold{0.02f};
		constexpr float FloorLineTraceRadius{0.005f};
		constexpr float DegreesToRadians{3.14159265358979f / 180.0f};

		// 이동하는 캐릭터 자신과 같은 액터의 다른 바디는 바닥·면 쿼리에서 뺍니다.
		PhysicsRuntime::FIgnoreBodyPredicate MakeIgnoreOwnActor(const Engine::UPrimitiveComponent* Primitive) {
			const Engine::AActor* Owner{Primitive != nullptr ? Primitive->GetOwner() : nullptr};

			return [Primitive, Owner](const PhysicsRuntime::FBodyInstance& Body) {
				const Engine::UPrimitiveComponent* Component{Body.GetOwnerComponent()};

				return Component == Primitive || (Component != nullptr && Owner != nullptr && Component->GetOwner() == Owner);
			};
		}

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

		// 폰이 아닌 액터(EnableActorRootMovement)는 폰 입력 버퍼가 없어 AddInputVector가 입력을 버리므로 그대로 씁니다.
		if (GetPawnOwner() == nullptr) {
			SimulateMove(StepTime, InputVector);
			return;
		}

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

	bool UCharacterMovementComponent::FindNavigationRecoveryLocation(FVector& OutLocation) const {
		const auto* World{GetWorld()};
		const auto* Capsule{CoreUObject::Cast<Engine::UCapsuleComponent>(GetUpdatedPrimitive())};
		const auto* Navigation{World != nullptr ? World->GetSubsystem<Engine::UNavigationSystem>() : nullptr};
		const auto* NavMesh{Navigation != nullptr ? CoreUObject::Cast<Engine::ARecastNavMesh>(Navigation->GetDefaultNavData()) : nullptr};
		if (NavMesh == nullptr || Capsule == nullptr || !Capsule->GetBodyInstance().IsValidBodyInstance() || !Capsule->GetBodyInstance().IsQueryCollisionEnabled()) {
			return false;
		}

		const auto& Body{Capsule->GetBodyInstance()};
		const FVector CurrentLocation{Capsule->GetTransform().mLocation};
		const FVector CapsuleOffset{0.0f, 0.0f, Capsule->GetScaledCapsuleHalfHeight().GetBase()};
		const float FloorProbeHeight{std::max(0.05f, 2.0f * NavMesh->GetCellHeight().GetBase())};
		const PhysicsRuntime::FIgnoreBodyPredicate IgnoreOwnActor{MakeIgnoreOwnActor(Capsule)};
		float LandingZ{};
		const auto IsUsable{[&](const FVector& Point) {
			const FVector ProbeStart{Point + CapsuleOffset + FVector{0.0f, 0.0f, FloorProbeHeight}};
			PhysicsRuntime::FBodySweepHit Ground{};
			if (!Body.Sweep({0.0f, 0.0f, -2.0f * FloorProbeHeight}, Ground, IgnoreOwnActor, ProbeStart - CurrentLocation) || Ground.mStartPenetrating || Ground.mImpactNormal.z < mWalkableFloorZ) {
				return false;
			}

			const auto* Floor{Ground.mBody != nullptr ? Ground.mBody->GetOwnerComponent() : nullptr};
			if (CoreUObject::Cast<Engine::UCapsuleComponent>(Floor) != nullptr) {
				return false;
			}

			const FVector Landing{ProbeStart - FVector{0.0f, 0.0f, Ground.mDistance.GetBase() - FloorSnapThreshold}};
			if (Body.HasBlockingOverlap(Landing - CurrentLocation, IgnoreOwnActor)) {
				return false;
			}

			LandingZ = Landing.z;
			return true;
		}};

		FVector Center{};
		if (!NavMesh->FindNearestPolygonCenter(CurrentLocation - CapsuleOffset, Center, IsUsable)) {
			return false;
		}

		OutLocation = {Center.x, Center.y, LandingZ};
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
		mWalkableFloorAngle = std::acos(mWalkableFloorZ) / DegreesToRadians;

		return true;
	}

	float UCharacterMovementComponent::GetWalkableFloorAngle() const {
		return mWalkableFloorAngle;
	}

	bool UCharacterMovementComponent::SetWalkableFloorAngle(float AngleDegrees) {
		if (!std::isfinite(AngleDegrees)) {
			return false;
		}

		mWalkableFloorAngle = std::clamp(AngleDegrees, 0.0f, 90.0f);
		mWalkableFloorZ = std::cos(mWalkableFloorAngle * DegreesToRadians);

		return true;
	}

	float UCharacterMovementComponent::GetMaxStepHeight() const {
		return mMaxStepHeight;
	}

	bool UCharacterMovementComponent::SetMaxStepHeight(float Height) {
		if (!std::isfinite(Height)) {
			return false;
		}

		mMaxStepHeight = std::max(0.0f, Height);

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

	bool UCharacterMovementComponent::IsWithinEdgeTolerance(const FVector& CapsuleLocation, const FVector& ImpactPoint) const {
		// 언리얼 IsWithinEdgeTolerance와 같이 닿은 점이 캡슐 축에서 반지름 거의 끝에 있으면 모서리로 봅니다.
		const auto* Capsule{CoreUObject::Cast<Engine::UCapsuleComponent>(GetUpdatedPrimitive())};

		if (Capsule == nullptr) {
			return true;
		}

		const float Radius{Capsule->GetScaledCapsuleRadius().GetBase()};
		const float DeltaX{ImpactPoint.x - CapsuleLocation.x};
		const float DeltaY{ImpactPoint.y - CapsuleLocation.y};
		const float Tolerance{std::max(SweepEdgeRejectDistance + 0.0001f, Radius - SweepEdgeRejectDistance)};

		return DeltaX * DeltaX + DeltaY * DeltaY < Tolerance * Tolerance;
	}

	Engine::FFindFloorResult UCharacterMovementComponent::FindFloor(float SweepDistance) const {
		Engine::FFindFloorResult Result{};
		const Engine::UPrimitiveComponent* Primitive{GetUpdatedPrimitive()};

		if (Primitive == nullptr || !Primitive->GetBodyInstance().IsValidBodyInstance() || SweepDistance <= 0.0f) {
			return Result;
		}

		const PhysicsRuntime::FIgnoreBodyPredicate IgnoreOwnActor{MakeIgnoreOwnActor(Primitive)};
		const FVector Location{Primitive->GetTransform().mLocation};
		PhysicsRuntime::FBodySweepHit SweepHit{};

		// 캡슐을 실제로 옮기지 않고 아래로 쓸어 봅니다.
		if (!Primitive->GetBodyInstance().Sweep({0.0f, 0.0f, -SweepDistance}, SweepHit, IgnoreOwnActor)) {
			return Result;
		}

		Result.mBlockingHit = true;
		Result.mFloorDist = SweepHit.mStartPenetrating ? 0.0f : SweepHit.mDistance.GetBase();
		Result.mImpactPoint = SweepHit.mImpactPoint;
		Result.mNormal = SweepHit.mImpactNormal;

		const FVector HitLocation{Location.x, Location.y, Location.z - Result.mFloorDist};
		const bool WithinEdge{SweepHit.mStartPenetrating || IsWithinEdgeTolerance(HitLocation, SweepHit.mImpactPoint)};
		if (WithinEdge && SweepHit.mImpactNormal.z >= mWalkableFloorZ) {
			Result.mWalkableFloor = true;
			return Result;
		}

		// 계단 모서리에 걸쳐 서 있으면 접촉 법선은 기울어도 디딘 면은 평평합니다. 면 법선으로 다시 판정합니다.
		if (WithinEdge && !SweepHit.mStartPenetrating) {
			const FVector SurfaceNormal{FindSurfaceNormal(HitLocation, SweepHit.mImpactPoint, SweepHit.mImpactNormal)};
			if (SurfaceNormal.z >= mWalkableFloorZ) {
				Result.mWalkableFloor = true;
				Result.mNormal = SurfaceNormal;
				return Result;
			}
		}

		// 스윕이 턱 모서리나 옆면에 먼저 닿으면 법선이 기울어 걷기 불가로 나옵니다.
		// 언리얼 ComputeFloorDist처럼 캡슐 중심에서 아래로 라인 트레이스해 발밑 바닥을 다시 확인합니다.
		const auto* Capsule{CoreUObject::Cast<Engine::UCapsuleComponent>(Primitive)};
		const Engine::UWorld* World{GetWorld()};
		const PhysicsRuntime::FPhysicsScene* PhysicsScene{World != nullptr ? World->GetPhysicsScene() : nullptr};

		if (Capsule == nullptr || PhysicsScene == nullptr) {
			return Result;
		}

		const float HalfHeight{Capsule->GetScaledCapsuleHalfHeight().GetBase()};
		PhysicsRuntime::FBodySweepHit LineHit{};

		if (!PhysicsScene->SweepSphere(Location, {0.0f, 0.0f, -(HalfHeight + SweepDistance)}, Core::FLength::FromBase(FloorLineTraceRadius), LineHit, IgnoreOwnActor) || LineHit.mStartPenetrating) {
			return Result;
		}

		const float LineFloorDist{LineHit.mDistance.GetBase() + FloorLineTraceRadius - HalfHeight};
		if (LineFloorDist <= SweepDistance && LineHit.mImpactNormal.z >= mWalkableFloorZ) {
			Result.mWalkableFloor = true;
			Result.mLineTrace = true;
			Result.mFloorDist = std::max(0.0f, LineFloorDist);
			Result.mImpactPoint = LineHit.mImpactPoint;
			Result.mNormal = LineHit.mImpactNormal;
		}

		return Result;
	}

	FVector UCharacterMovementComponent::FindSurfaceNormal(const FVector& CapsuleLocation, const FVector& ImpactPoint, const FVector& ContactNormal) const {
		// 우리 스윕은 접촉 법선만 돌려주어 계단 모서리에서는 캡슐 쪽으로 기울어집니다(언리얼은 면 법선 ImpactNormal을 따로 줍니다).
		// 닿은 점에서 캡슐 반대쪽으로 1 cm 들어간 곳을 5 cm 위에서 아래로 트레이스해 그 면의 법선을 얻습니다.
		const Engine::UPrimitiveComponent* Primitive{GetUpdatedPrimitive()};
		const Engine::UWorld* World{GetWorld()};
		const PhysicsRuntime::FPhysicsScene* PhysicsScene{World != nullptr ? World->GetPhysicsScene() : nullptr};
		FVector Outward{ImpactPoint.x - CapsuleLocation.x, ImpactPoint.y - CapsuleLocation.y, 0.0f};
		const float OutwardLength{Outward.Length()};

		if (Primitive == nullptr || PhysicsScene == nullptr || OutwardLength < 0.0001f) {
			return ContactNormal;
		}

		Outward = Outward / OutwardLength;
		const FVector Start{ImpactPoint + Outward * 0.01f + FVector{0.0f, 0.0f, 0.05f}};
		PhysicsRuntime::FBodySweepHit SurfaceHit{};

		if (!PhysicsScene->SweepSphere(Start, {0.0f, 0.0f, -0.1f}, Core::FLength::FromBase(FloorLineTraceRadius), SurfaceHit, MakeIgnoreOwnActor(Primitive)) || SurfaceHit.mStartPenetrating) {
			return ContactNormal;
		}

		// 닿은 높이가 원래 접촉점과 2 cm 넘게 다르면 다른 면이므로 쓰지 않습니다.
		return std::abs(SurfaceHit.mImpactPoint.z - ImpactPoint.z) <= 0.02f ? SurfaceHit.mImpactNormal : ContactNormal;
	}

	bool UCharacterMovementComponent::StepUp(const FVector& Delta, const Engine::FHitResult& Hit, const FQuat& Rotation) {
		// 언리얼 CharacterMovementComponent::StepUp을 단순화했습니다.
		Engine::USceneComponent* Updated{GetUpdatedComponent()};
		const auto* Capsule{CoreUObject::Cast<Engine::UCapsuleComponent>(GetUpdatedPrimitive())};

		const float MaxStepHeight{mAllowActorRootMovement ? std::min(mMaxStepHeight, PatrolStepHeight) : mMaxStepHeight};
		if (Updated == nullptr || Capsule == nullptr || MaxStepHeight <= 0.0f
			|| !Hit.mBlockingHit || Hit.mStartPenetrating || Delta.IsNearlyZero()) {
			return false;
		}

		// 언리얼 ACharacter는 캡슐의 CanCharacterStepUpOn을 ECB_No로 두어 다른 캐릭터 위로 올라서지 않습니다.
		if (CoreUObject::Cast<Engine::UCapsuleComponent>(Hit.GetComponent()) != nullptr
			|| (mAllowActorRootMovement && CoreUObject::Cast<Engine::UStaticMeshComponent>(Hit.GetComponent()) == nullptr)) {
			return false;
		}

		const FVector OldLocation{Updated->GetTransform().mLocation};
		const float Radius{Capsule->GetScaledCapsuleRadius().GetBase()};
		const float HalfHeight{Capsule->GetScaledCapsuleHalfHeight().GetBase()};
		const float InitialImpactZ{Hit.mImpactPoint.z};

		// 아래 반구보다 높은 곳(원통 옆면)에 닿았으면 턱이 아니라 벽입니다.
		if (InitialImpactZ > OldLocation.z + (HalfHeight - Radius)) {
			return false;
		}

		float StepTravelUpHeight{MaxStepHeight};
		float StepTravelDownHeight{MaxStepHeight};
		float PawnInitialFloorBaseZ{OldLocation.z - HalfHeight};
		float PawnFloorPointZ{PawnInitialFloorBaseZ};
		const Engine::FFindFloorResult CurrentFloor{FindFloor(MaxStepHeight + MaxFloorDistance)};

		if (CurrentFloor.mWalkableFloor) {
			const float FloorDist{std::max(0.0f, CurrentFloor.mFloorDist)};
			PawnInitialFloorBaseZ -= FloorDist;
			StepTravelUpHeight = std::max(StepTravelUpHeight - FloorDist, 0.0f);
			StepTravelDownHeight = MaxStepHeight + MaxFloorDistance * 2.0f;
			const bool HitVerticalFace{!IsWithinEdgeTolerance(Hit.mLocation, Hit.mImpactPoint)};
			PawnFloorPointZ = !CurrentFloor.mLineTrace && !HitVerticalFace ? CurrentFloor.mImpactPoint.z : PawnFloorPointZ - CurrentFloor.mFloorDist;
		}

		// 닿은 점이 현재 바닥보다 낮으면 올라설 턱이 없습니다.
		if (InitialImpactZ <= PawnInitialFloorBaseZ) {
			return false;
		}

		const auto RevertMove{[this, Updated, &OldLocation, &Rotation]() {
			MoveUpdatedComponent(OldLocation - Updated->GetTransform().mLocation, Rotation, false);
			return false;
		}};

		Engine::FHitResult UpHit{};
		MoveUpdatedComponent({0.0f, 0.0f, StepTravelUpHeight}, Rotation, true, &UpHit);
		if (UpHit.mStartPenetrating) {
			return RevertMove();
		}

		const FVector RaisedLocation{Updated->GetTransform().mLocation};
		Engine::FHitResult ForwardHit{};
		MoveUpdatedComponent(Delta, Rotation, true, &ForwardHit);

		if (ForwardHit.mBlockingHit) {
			if (ForwardHit.mStartPenetrating) {
				return RevertMove();
			}

			SlideAlongSurface(Delta, ForwardHit);
			const FVector Advanced{Updated->GetTransform().mLocation - RaisedLocation};

			if (Advanced.x * Advanced.x + Advanced.y * Advanced.y < 0.000001f) {
				return RevertMove();
			}
		}

		Engine::FHitResult DownHit{};
		MoveUpdatedComponent({0.0f, 0.0f, -StepTravelDownHeight}, Rotation, true, &DownHit);
		if (DownHit.mStartPenetrating
			|| (mAllowActorRootMovement && (!DownHit.mBlockingHit || DownHit.mLocation.z <= OldLocation.z))) {
			return RevertMove();
		}

		if (DownHit.mBlockingHit) {
			// 올라선 바닥이 원래 바닥보다 MaxStepHeight 넘게 높으면 턱이 아닙니다.
			if (DownHit.mImpactPoint.z - PawnFloorPointZ > MaxStepHeight) {
				return RevertMove();
			}

			// 계단 윗면 모서리에 내려 디디면 접촉 법선이 기울어 있으므로 면 법선으로 판정합니다(언리얼 IsWalkable은 ImpactNormal 사용).
			const FVector DownSurfaceNormal{FindSurfaceNormal(DownHit.mLocation, DownHit.mImpactPoint, DownHit.mImpactNormal)};
			if (DownSurfaceNormal.z < mWalkableFloorZ) {
				if (Delta.Dot(DownSurfaceNormal) < 0.0f || DownHit.mLocation.z > OldLocation.z) {
					return RevertMove();
				}
			}

			if (!IsWithinEdgeTolerance(DownHit.mLocation, DownHit.mImpactPoint)) {
				return RevertMove();
			}
		}

		return true;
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

		if (!MoveDelta.IsNearlyZero(0.00001f) || NextRotation != Updated->GetTransform().mRotation) {
			SafeMoveUpdatedComponent(MoveDelta, NextRotation, true, MoveHit);

			if (MoveHit.mBlockingHit) {
				if (FollowFloor && !MoveHit.mStartPenetrating && MoveHit.mNormal.z >= mWalkableFloorZ) {
					const FVector RemainingDelta{HorizontalDelta * (1.0f - std::clamp(MoveHit.mTime, 0.0f, 1.0f))};
					const FVector RampDelta{MakeFloorMoveDelta(RemainingDelta, MoveHit.mNormal)};
					Engine::FHitResult RampHit{};
					SafeMoveUpdatedComponent(RampDelta, NextRotation, true, RampHit);
					SlideAlongSurface(RampDelta, RampHit);
				} else if (!FollowFloor || !StepUp(HorizontalDelta * (1.0f - std::clamp(MoveHit.mTime, 0.0f, 1.0f)), MoveHit, NextRotation)) {
					SlideAlongSurface(MoveDelta, MoveHit);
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

		// 언리얼 FindFloor처럼 MaxStepHeight 안에 걸을 수 있는 바닥이 있으면 걷기를 유지하고 그 바닥에 내려 붙습니다.
		// 바닥이 없을 때만 낙하로 바꾸므로 턱 모서리를 스치거나 계단을 내려갈 때 공중 판정이 되지 않습니다.
		if (FollowFloor) {
			const Engine::FFindFloorResult Floor{FindFloor(std::max(mMaxStepHeight, std::abs(MoveDelta.z)) + MaxFloorDistance)};

			if (!Floor.mWalkableFloor) {
				SetMovementMode(Engine::EMovementMode::Falling);
			} else {
				mWalkingFloorNormal = Floor.mNormal;

				if (Floor.mFloorDist > FloorSnapThreshold) {
					Engine::FHitResult SnapHit{};
					SafeMoveUpdatedComponent(FVector{0.0f, 0.0f, -Floor.mFloorDist}, NextRotation, true, SnapHit);
				}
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
				} else if (Velocity.z <= 0.0f && Hit.mNormal.z > 0.0001f) {
					// 언리얼 ShouldCheckForValidLandingSpot처럼 턱 모서리에 떨어지면 발밑 바닥을 다시 찾아 착지합니다.
					const Engine::FFindFloorResult Floor{FindFloor(MaxFloorDistance)};

					if (Floor.mWalkableFloor) {
						Velocity.z = 0.0f;
						mMovementMode = Engine::EMovementMode::Walking;
						mWalkingFloorNormal = Floor.mNormal;
					}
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
