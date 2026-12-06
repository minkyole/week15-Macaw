#include "Engine/Component/UPathFollowingComponent.h"

#include "CoreUObject/Reflection/Cast.h"
#include "Engine/ACharacter.h"
#include "Engine/Component/UCapsuleComponent.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/FPrimitiveDrawInterface.h"
#include "Engine/Navigation/ARecastNavMesh.h"
#include "Engine/Navigation/UNavigationSystem.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Engine {

	namespace {
		constexpr float CornerRadius{0.2f};
		constexpr float AvoidanceCornerRadius{0.65f};
		constexpr float AcceptanceRadius{0.15f};
		constexpr float HeightTolerance{0.45f};
		constexpr float ProgressDistance{0.025f};
		constexpr float BlockedTime{1.0f};
		constexpr float AvoidanceBlockedTime{2.5f};
		constexpr float SideProbeDistance{0.85f};
		constexpr float SteeringProbeDistance{0.35f};
		constexpr float AvoidanceDetectPadding{1.15f};
		constexpr float AvoidanceSeparationPadding{0.35f};
		constexpr float AvoidanceCorridorPadding{0.45f};
		constexpr float MinCapsuleRadius{0.25f};

		struct FAvoidanceSteering {
			FVector mAvoidance{};
			float mForwardSuppression{};
			const Engine::AActor* mBlocker{};
			float mBlockerDistance{};
			float mBlockerLateral{};
			float mCombinedRadius{};
			float mSideWeight{};
			bool mHeadOn{};
			bool mHasNearbyCharacter{};
		};

		FVector GetFeetLocation(const Engine::UCapsuleComponent& Capsule) {
			return Capsule.GetWorldMatrix().TransformPosition({}) - FVector{0.0f, 0.0f, Capsule.GetScaledCapsuleHalfHeight().GetBase()};
		}

		const UCapsuleComponent* FindCapsule(const AActor& Actor) {
			const auto* Character{CoreUObject::Cast<ACharacter>(&Actor)};
			return Character != nullptr ? Character->GetCapsuleComponent()
				: CoreUObject::Cast<UCapsuleComponent>(Actor.GetRootComponent());
		}

		const UCharacterMovementComponent* FindCharacterMovement(const AActor& Actor) {
			if (const auto* Character{CoreUObject::Cast<ACharacter>(&Actor)}) {
				return Character->GetCharacterMovement();
			}
			for (const auto& Component : Actor.GetComponents()) {
				if (const auto* Movement{CoreUObject::Cast<UCharacterMovementComponent>(Component.get())}) {
					return Movement;
				}
			}
			return nullptr;
		}

		// 주변 NPC/캐릭터 캡슐을 감지해 우측 통행 기반 접선 우회와 근접 분리 벡터를 계산한다.
		FAvoidanceSteering ComputeAvoidanceSteering(std::span<UCapsuleComponent* const> Capsules, const AActor& SelfActor, const UCapsuleComponent& SelfCapsule, const FVector& FeetLocation, const FVector& GoalDir, float DistanceToGoal, bool IsFinalPoint) {
			FAvoidanceSteering Result{};
			const float SelfRadius{std::max(SelfCapsule.GetScaledCapsuleRadius().GetBase(), MinCapsuleRadius)};
			const float SelfTop{FeetLocation.z + 2.0f * SelfCapsule.GetScaledCapsuleHalfHeight().GetBase()};
			const FVector Right{-GoalDir.y, GoalDir.x, 0.0f};

			// 최종 목적지 바로 앞에서는 과도한 회피로 목적지를 맴돌지 않도록 가중치를 낮춘다.
			const float GoalWeight{IsFinalPoint && DistanceToGoal < AcceptanceRadius * 3.0f ? std::clamp((DistanceToGoal - AcceptanceRadius) / (AcceptanceRadius * 2.0f), 0.2f, 1.0f) : 1.0f};

			for (const UCapsuleComponent* OtherCapsule : Capsules) {
				const AActor* OtherActor{OtherCapsule->GetOwner()};
				if (OtherActor == nullptr || OtherActor == &SelfActor || OtherActor->IsPendingDestroy() || OtherCapsule->GetCollisionEnabled() == PhysicsRuntime::ECollisionEnabled::NoCollision || (OtherCapsule != OtherActor->GetRootComponent() && OtherCapsule != FindCapsule(*OtherActor))) {
					continue;
				}

				const FVector OtherFeet{GetFeetLocation(*OtherCapsule)};
				const float CombinedRadius{SelfRadius + std::max(OtherCapsule->GetScaledCapsuleRadius().GetBase(), MinCapsuleRadius)};
				const float DetectRange{CombinedRadius + AvoidanceDetectPadding};
				const FVector ToOther{OtherFeet.x - FeetLocation.x, OtherFeet.y - FeetLocation.y, 0.0f};
				const float DistanceSquared{ToOther.LengthSquared()};
				if (DistanceSquared >= DetectRange * DetectRange || OtherFeet.z > SelfTop || OtherFeet.z + 2.0f * OtherCapsule->GetScaledCapsuleHalfHeight().GetBase() < FeetLocation.z) {
					continue;
				}

				const float Distance{std::sqrt(DistanceSquared)};
				const float ForwardDistance{ToOther.Dot(GoalDir)};
				const float LateralOffset{ToOther.Dot(Right)};
				const float SeparationRange{CombinedRadius + AvoidanceSeparationPadding};
				const float CorridorWidth{CombinedRadius + AvoidanceCorridorPadding};
				const bool BlockingForward{ForwardDistance > 0.0f && std::abs(LateralOffset) < CorridorWidth};
				const bool InSeparationRange{Distance < SeparationRange};
				if (!InSeparationRange && !BlockingForward) {
					continue;
				}

				Result.mHasNearbyCharacter = true;
				if (InSeparationRange) {
					const FVector AwayDirection{Distance > 0.001f ? -ToOther / Distance : Right};
					Result.mAvoidance += AwayDirection * ((SeparationRange - Distance) / SeparationRange * 1.35f);
				}

				if (!BlockingForward) {
					continue;
				}

				const float Urgency{(1.0f - Distance / DetectRange) * (1.0f - std::abs(LateralOffset) / CorridorWidth)};
				if (Urgency > Result.mSideWeight) {
					const auto* OtherMovement{FindCharacterMovement(*OtherActor)};
					Result.mBlocker = OtherActor;
					Result.mSideWeight = Urgency;
					Result.mBlockerDistance = ForwardDistance;
					Result.mBlockerLateral = LateralOffset;
					Result.mCombinedRadius = CombinedRadius;
					Result.mHeadOn = OtherMovement != nullptr && OtherMovement->GetVelocity().Dot(GoalDir) < -0.25f;
				}

				if (std::abs(LateralOffset) < CombinedRadius + 0.04f) {
					const float ForwardGap{std::max(0.0f, ForwardDistance - CombinedRadius)};
					Result.mForwardSuppression = std::max(Result.mForwardSuppression, 1.0f - std::clamp(ForwardGap / 0.75f, 0.0f, 1.0f));
				}
			}

			Result.mAvoidance *= GoalWeight;
			Result.mSideWeight *= GoalWeight * 2.4f;
			return Result;
		}

		float GetSideRoom(const ARecastNavMesh* Nav, const FVector& FeetLocation, const FVector& Side) {
			float Fraction{};
			FVector Normal{};
			if (Nav == nullptr || !Nav->TraceNavigation(FeetLocation, FeetLocation + Side * SideProbeDistance, HeightTolerance, Fraction, Normal)) {
				return SideProbeDistance;
			}

			return Fraction * SideProbeDistance;
		}

		FVector ConstrainSteering(const ARecastNavMesh* Nav, const FVector& FeetLocation, const FVector& Steering) {
			float Fraction{};
			FVector Normal{};
			if (Nav == nullptr || !Nav->TraceNavigation(FeetLocation, FeetLocation + Steering * SteeringProbeDistance, HeightTolerance, Fraction, Normal) || Fraction >= 1.0f) {
				return Steering;
			}

			const FVector AcrossBoundary{Normal.x, Normal.y, 0.0f};
			const FVector Slide{Steering - AcrossBoundary * Steering.Dot(AcrossBoundary)};
			if (Slide.IsNearlyZero() || !Nav->TraceNavigation(FeetLocation, FeetLocation + Slide * SteeringProbeDistance, HeightTolerance, Fraction, Normal)) {
				return {};
			}

			return Slide * Fraction;
		}

		float RequiredSideRoom(const FAvoidanceSteering& Avoidance, float Side) {
			const float MissingClearance{Avoidance.mCombinedRadius + 0.06f + Avoidance.mBlockerLateral * Side};
			return std::max(0.0f, MissingClearance * (Avoidance.mHeadOn ? 0.5f : 1.0f));
		}
	}

	UPathFollowingComponent::UPathFollowingComponent() {
		GetPrimaryComponentTick().SetCanEverTick(false);
	}

	bool UPathFollowingComponent::RequestMove(Engine::ACharacter& Character, const FVector& Goal) {
		auto* Movement{Character.GetCharacterMovement()};
		return Movement != nullptr && RequestMove(*Movement, Goal);
	}

	bool UPathFollowingComponent::RequestMove(Engine::UCharacterMovementComponent& Movement, const FVector& Goal) {
		auto* Actor{Movement.GetOwner()};
		const auto* Capsule{Actor != nullptr ? FindCapsule(*Actor) : nullptr};
		const auto* World{Actor != nullptr ? Actor->GetWorld() : nullptr};
		const auto* Navigation{World != nullptr ? World->GetSubsystem<Engine::UNavigationSystem>() : nullptr};
		if (Capsule == nullptr || Navigation == nullptr) {
			return false;
		}

		Engine::FNavigationPath Path{Navigation->FindPath(GetFeetLocation(*Capsule), Goal)};
		if (Path.mStatus != Engine::ENavigationPathStatus::Complete || Path.mPoints.empty()) {
			return false;
		}

		mMovingActor = CoreUObject::MakeObjectRef(Actor);
		mPoints = std::move(Path.mPoints);
		mPointIndex = 0;
		mBestDistance = std::numeric_limits<float>::infinity();
		mTimeWithoutProgress = 0.0f;
		mSmoothedAvoidance = {};
		mAvoidanceSide = 0.0f;
		return true;
	}

	Engine::EPathFollowingStatus UPathFollowingComponent::Advance(Engine::ACharacter& Character, float DeltaTime) {
		if (auto* Movement{Character.GetCharacterMovement()}) {
			return Advance(*Movement, DeltaTime);
		}
		if (HasActivePath() && std::isfinite(DeltaTime) && DeltaTime > 0.0f) {
			CancelMove();
			return Engine::EPathFollowingStatus::Blocked;
		}
		return HasActivePath() ? Engine::EPathFollowingStatus::Moving : Engine::EPathFollowingStatus::Idle;
	}

	Engine::EPathFollowingStatus UPathFollowingComponent::Advance(Engine::UCharacterMovementComponent& Movement, float DeltaTime) {
		if (mPoints.empty()) {
			return Engine::EPathFollowingStatus::Idle;
		}

		if (!std::isfinite(DeltaTime) || DeltaTime <= 0.0f) {
			return Engine::EPathFollowingStatus::Moving;
		}

		auto* Actor{Movement.GetOwner()};
		const auto* Capsule{Actor != nullptr ? FindCapsule(*Actor) : nullptr};
		const auto* World{Actor != nullptr ? Actor->GetWorld() : nullptr};
		if (Capsule == nullptr || World == nullptr) {
			CancelMove();
			return Engine::EPathFollowingStatus::Blocked;
		}

		mMovingActor = CoreUObject::MakeObjectRef(Actor);
		const FVector FeetLocation{GetFeetLocation(*Capsule)};
		for (; mPointIndex < mPoints.size(); ++mPointIndex) {
			const FVector Offset{mPoints[mPointIndex] - FeetLocation};
			const FVector Direction{Offset.x, Offset.y, 0.0f};
			const float Distance{Direction.Length()};
			const bool IsFinalPoint{mPointIndex + 1 == mPoints.size()};
			const float Radius{IsFinalPoint ? AcceptanceRadius : CornerRadius};
			if (Distance <= Radius && std::abs(Offset.z) <= HeightTolerance) {
				mBestDistance = std::numeric_limits<float>::infinity();
				mTimeWithoutProgress = 0.0f;
				continue;
			}

			FAvoidanceSteering Avoidance{};
			const FVector GoalDir{Distance > 0.0001f ? Direction / Distance : FVector{}};
			if (Distance > 0.0001f) {
				Avoidance = ComputeAvoidanceSteering(World->GetRegisteredCapsules(), *Actor, *Capsule, FeetLocation, GoalDir, Distance, IsFinalPoint);
			}

			const auto* Navigation{Avoidance.mHasNearbyCharacter || !mSmoothedAvoidance.IsNearlyZero() ? World->GetSubsystem<Engine::UNavigationSystem>() : nullptr};
			const auto* Nav{Navigation != nullptr ? CoreUObject::Cast<Engine::ARecastNavMesh>(Navigation->GetDefaultNavData()) : nullptr};

			// 회피로 인해 중간 웨이포인트 옆을 스쳐 지나갈 때 되돌아가지 않도록 통과 반경을 완화한다.
			if (!IsFinalPoint && Avoidance.mHasNearbyCharacter && Distance <= AvoidanceCornerRadius && std::abs(Offset.z) <= HeightTolerance) {
				float Fraction{};
				FVector Normal{};
				if (Nav != nullptr && Nav->TraceNavigation(FeetLocation, mPoints[mPointIndex + 1], HeightTolerance, Fraction, Normal) && Fraction >= 1.0f) {
					mBestDistance = std::numeric_limits<float>::infinity();
					mTimeWithoutProgress = 0.0f;
					continue;
				}
			}

			const float DistanceToPoint{Offset.Length()};
			if (DistanceToPoint + ProgressDistance < mBestDistance) {
				mBestDistance = DistanceToPoint;
				mTimeWithoutProgress = 0.0f;
			} else {
				mTimeWithoutProgress += DeltaTime;
			}

			const FVector Right{-GoalDir.y, GoalDir.x, 0.0f};
			bool Yielding{};
			if (Avoidance.mBlocker != nullptr) {
				float Side{mAvoidanceSide};
				if (Side == 0.0f) {
					Side = !Avoidance.mHeadOn && Avoidance.mBlockerLateral > Avoidance.mCombinedRadius * 0.35f ? -1.0f : 1.0f;
				}
				float Room{GetSideRoom(Nav, FeetLocation, Right * Side)};
				if (Room + 0.04f < RequiredSideRoom(Avoidance, Side)) {
					const float OtherRoom{GetSideRoom(Nav, FeetLocation, -Right * Side)};
					if (OtherRoom + 0.04f >= RequiredSideRoom(Avoidance, -Side)) {
						Side = -Side;
						Room = OtherRoom;
					} else if (Avoidance.mHeadOn && Avoidance.mBlockerDistance < Avoidance.mCombinedRadius + 0.85f) {
						Yielding = Actor->GetGuid().mBytes > Avoidance.mBlocker->GetGuid().mBytes;
					}
				}

				const float SideScale{std::min(1.0f, Room / 0.50f)};
				Avoidance.mAvoidance += Right * (Side * Avoidance.mSideWeight * SideScale);
				mAvoidanceSide = Side;
			} else {
				mAvoidanceSide = 0.0f;
			}

			const float ActiveBlockedTime{Avoidance.mHasNearbyCharacter ? AvoidanceBlockedTime : BlockedTime};
			if (mTimeWithoutProgress >= ActiveBlockedTime) {
				CancelMove();
				return Engine::EPathFollowingStatus::Blocked;
			}

			const float MaxSpeed{Movement.GetMaxWalkSpeed()};
			if (Distance > 0.0001f && MaxSpeed > 0.0f) {
				const float SmoothRate{Avoidance.mHasNearbyCharacter ? 8.0f : 10.0f};
				const float BlendAlpha{std::clamp(DeltaTime * SmoothRate, 0.0f, 1.0f)};
				mSmoothedAvoidance = mSmoothedAvoidance + (Avoidance.mAvoidance - mSmoothedAvoidance) * BlendAlpha;

				const float GoalScale{1.0f - Avoidance.mForwardSuppression};
				const FVector Steering{Yielding ? -GoalDir * 0.55f : (GoalDir * GoalScale + mSmoothedAvoidance).ClampedLength(1.0f)};
				const FVector SafeSteering{ConstrainSteering(Nav, FeetLocation, Steering)};
				const float Deceleration{std::min(Movement.GetMaxAcceleration(), Movement.GetBrakingDecelerationWalking())};
				const float Speed{Deceleration > 0.0f ? std::sqrt(2.0f * Deceleration * Distance) : MaxSpeed};
				Movement.AddWalkingInput(SafeSteering * std::min(Speed / MaxSpeed, 1.0f));
			}

			return Engine::EPathFollowingStatus::Moving;
		}

		CancelMove();
		if (Movement.IsMovingOnGround()) {
			Movement.StopMovementImmediately();
		}

		return Engine::EPathFollowingStatus::Arrived;
	}

	void UPathFollowingComponent::CancelMove() {
		mMovingActor.Reset();
		mPoints.clear();
		mPointIndex = 0;
		mBestDistance = 0.0f;
		mTimeWithoutProgress = 0.0f;
		mSmoothedAvoidance = {};
		mAvoidanceSide = 0.0f;
	}

	bool UPathFollowingComponent::HasActivePath() const {
		return !mPoints.empty();
	}

	void UPathFollowingComponent::DrawMovementPath(Engine::FPrimitiveDrawInterface& DrawInterface, float Thickness) const {
		if (mPointIndex >= mPoints.size()) {
			return;
		}

		const auto* Actor{mMovingActor.Get()};
		if (Actor == nullptr || Actor->IsPendingDestroy() || Actor->GetWorld() != GetWorld()) {
			return;
		}

		const auto* Capsule{FindCapsule(*Actor)};
		if (Capsule == nullptr) {
			return;
		}

		const FVector Offset{0.0f, 0.0f, 0.15f};
		const FVector Color{1.0f, 0.7f, 0.15f};
		FVector Start{GetFeetLocation(*Capsule) + Offset};

		for (Index_t PointIndex{mPointIndex}; PointIndex < mPoints.size(); ++PointIndex) {
			const FVector End{mPoints[PointIndex] + Offset};
			DrawInterface.DrawLine(Start, End, Color, true, Thickness, 1.0f, false);
			Start = End;
		}

		const FVector MarkerX{0.15f, 0.0f, 0.0f};
		const FVector MarkerY{0.0f, 0.15f, 0.0f};
		DrawInterface.DrawLine(Start - MarkerX, Start + MarkerX, Color, true, Thickness, 1.0f, false);
		DrawInterface.DrawLine(Start - MarkerY, Start + MarkerY, Color, true, Thickness, 1.0f, false);
	}

}
