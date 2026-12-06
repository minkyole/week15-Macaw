#include "Engine/Component/UPathFollowingComponent.h"

#include "CoreUObject/Reflection/Cast.h"
#include "Engine/ACharacter.h"
#include "Engine/Component/UCapsuleComponent.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/FPrimitiveDrawInterface.h"
#include "Engine/Navigation/UNavigationSystem.h"
#include "Engine/ULevel.h"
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
		constexpr float AvoidanceFlipDelay{0.6f};
		constexpr float AvoidanceFlipCooldown{1.5f};
		constexpr float AvoidanceDetectPadding{1.15f};
		constexpr float AvoidanceSeparationPadding{0.35f};
		constexpr float AvoidanceCorridorPadding{0.45f};
		constexpr float MinCapsuleRadius{0.25f};

		struct FAvoidanceSteering {
			FVector mAvoidance{};
			float mForwardSuppression{};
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
		FAvoidanceSteering ComputeAvoidanceSteering(const UWorld& World, const AActor& SelfActor,
			const UCapsuleComponent& SelfCapsule, const FVector& FeetLocation, const FVector& GoalDir,
			float DistanceToGoal, bool IsFinalPoint, float AvoidanceSide, bool ForcePreferredSide) {
			FAvoidanceSteering Result{};
			const float SelfRadius{std::max(SelfCapsule.GetScaledCapsuleRadius().GetBase(), MinCapsuleRadius)};
			const float SelfHalfHeight{SelfCapsule.GetScaledCapsuleHalfHeight().GetBase()};
			const FVector Right{GoalDir.y, -GoalDir.x, 0.0f};

			// 최종 목적지 바로 앞에서는 과도한 회피로 목적지를 맴돌지 않도록 가중치를 낮춘다.
			const float GoalWeight{IsFinalPoint && DistanceToGoal < AcceptanceRadius * 3.0f
				? std::clamp((DistanceToGoal - AcceptanceRadius) / (AcceptanceRadius * 2.0f), 0.2f, 1.0f)
				: 1.0f};

			for (const auto* Level : World.GetActiveLevels()) {
				if (Level == nullptr) {
					continue;
				}
				for (const auto& OtherActorPtr : Level->GetActors()) {
					const AActor* OtherActor{OtherActorPtr.get()};
					if (OtherActor == nullptr || OtherActor == &SelfActor || OtherActor->IsPendingDestroy()) {
						continue;
					}

					const UCapsuleComponent* OtherCapsule{FindCapsule(*OtherActor)};
					if (OtherCapsule == nullptr
						|| OtherCapsule->GetCollisionEnabled() == PhysicsRuntime::ECollisionEnabled::NoCollision) {
						continue;
					}

					const FVector OtherFeet{GetFeetLocation(*OtherCapsule)};
					const float OtherHalfHeight{OtherCapsule->GetScaledCapsuleHalfHeight().GetBase()};
					if (std::abs(OtherFeet.z - FeetLocation.z) > SelfHalfHeight + OtherHalfHeight) {
						continue;
					}

					const float OtherRadius{std::max(OtherCapsule->GetScaledCapsuleRadius().GetBase(), MinCapsuleRadius)};
					const float CombinedRadius{SelfRadius + OtherRadius};
					const float DetectRange{CombinedRadius + AvoidanceDetectPadding};

					const FVector ToOther{OtherFeet.x - FeetLocation.x, OtherFeet.y - FeetLocation.y, 0.0f};
					const float DistSq{ToOther.LengthSquared()};
					if (DistSq >= DetectRange * DetectRange) {
						continue;
					}

					const float Dist{std::sqrt(DistSq)};
					const FVector ToOtherDir{Dist > 0.001f ? (ToOther / Dist) : Right};
					const float ForwardDist{ToOther.Dot(GoalDir)};
					const float LateralOffset{ToOther.Dot(Right)};
					const float SeparationRange{CombinedRadius + AvoidanceSeparationPadding};
					const float CorridorWidth{CombinedRadius + AvoidanceCorridorPadding};

					const bool InSeparationRange{Dist < SeparationRange};
					const bool BlockingForward{ForwardDist > -CombinedRadius * 0.5f && std::abs(LateralOffset) < CorridorWidth};
					if (!InSeparationRange && !BlockingForward) {
						continue;
					}

					Result.mHasNearbyCharacter = true;

					// 마주 오는 상대인지 확인해 정면 교착 시 서로 일관된 방향(우측 통행)으로 비키게 한다.
					const auto* OtherMovement{FindCharacterMovement(*OtherActor)};
					FVector OtherVelocity{};
					if (OtherMovement != nullptr) {
						const FVector Vel{OtherMovement->GetVelocity()};
						OtherVelocity = {Vel.x, Vel.y, 0.0f};
					}
					const bool ApproachingHeadOn{OtherVelocity.Dot(GoalDir) < -0.25f};

					float PreferredSide{AvoidanceSide};
					if (!ForcePreferredSide && !ApproachingHeadOn && std::abs(LateralOffset) > CombinedRadius * 0.35f) {
						PreferredSide = LateralOffset > 0.0f ? -1.0f : 1.0f;
					}
					const FVector TangentDir{Right * PreferredSide};

					if (InSeparationRange) {
						const float SeparationStrength{(SeparationRange - Dist) / SeparationRange};
						const FVector AwayDir{Dist > 0.001f ? -ToOtherDir : TangentDir};
						Result.mAvoidance += AwayDir * (SeparationStrength * 1.6f);
						if (ForwardDist > 0.0f) {
							Result.mAvoidance += TangentDir * (SeparationStrength * 1.4f);
						}
					}

					if (BlockingForward) {
						const float DistanceFactor{1.0f - std::clamp(Dist / DetectRange, 0.0f, 1.0f)};
						const float LateralFactor{1.0f - std::clamp(std::abs(LateralOffset) / CorridorWidth, 0.0f, 1.0f)};
						const float Urgency{DistanceFactor * (0.35f + 0.65f * LateralFactor)};
						Result.mAvoidance += TangentDir * (Urgency * 2.2f);

						if (ForwardDist > 0.0f && Dist < CombinedRadius + 0.35f) {
							const float BlockRatio{1.0f - std::clamp((Dist - CombinedRadius * 0.5f) / (CombinedRadius * 0.5f + 0.35f), 0.0f, 1.0f)};
							Result.mForwardSuppression = std::max(Result.mForwardSuppression, BlockRatio * 0.85f);
						}
					}
				}
			}

			Result.mAvoidance *= GoalWeight;
			Result.mForwardSuppression *= GoalWeight;
			return Result;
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
		mAvoidanceSide = 1.0f;
		mAvoidanceFlipTimer = 0.0f;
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

		if (mAvoidanceFlipTimer > 0.0f) {
			mAvoidanceFlipTimer = std::max(0.0f, mAvoidanceFlipTimer - DeltaTime);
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
			const FVector GoalDir{Distance > 0.0001f ? (Direction / Distance) : FVector{}};
			if (Distance > 0.0001f) {
				Avoidance = ComputeAvoidanceSteering(*World, *Actor, *Capsule, FeetLocation, GoalDir,
					Distance, IsFinalPoint, mAvoidanceSide, mAvoidanceFlipTimer > 0.0f);
			}

			// 회피로 인해 중간 웨이포인트 옆을 스쳐 지나갈 때 되돌아가지 않도록 통과 반경을 완화한다.
			if (!IsFinalPoint && Avoidance.mHasNearbyCharacter && Distance <= AvoidanceCornerRadius
				&& std::abs(Offset.z) <= HeightTolerance) {
				mBestDistance = std::numeric_limits<float>::infinity();
				mTimeWithoutProgress = 0.0f;
				continue;
			}

			const float DistanceToPoint{Offset.Length()};
			if (DistanceToPoint + ProgressDistance < mBestDistance) {
				mBestDistance = DistanceToPoint;
				mTimeWithoutProgress = 0.0f;
			} else {
				mTimeWithoutProgress += DeltaTime;
			}

			// 한쪽 우회 방향이 벽 등에 막혔을 때 반대쪽 우회를 시도한다.
			if (Avoidance.mHasNearbyCharacter && mTimeWithoutProgress >= AvoidanceFlipDelay
				&& mAvoidanceFlipTimer <= 0.0f && Distance > 0.0001f) {
				mAvoidanceSide = -mAvoidanceSide;
				mAvoidanceFlipTimer = AvoidanceFlipCooldown;
				Avoidance = ComputeAvoidanceSteering(*World, *Actor, *Capsule, FeetLocation, GoalDir,
					Distance, IsFinalPoint, mAvoidanceSide, true);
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

				const float GoalScale{std::clamp(1.0f - Avoidance.mForwardSuppression, 0.15f, 1.0f)};
				FVector SteerDirection{GoalDir * GoalScale + mSmoothedAvoidance};
				SteerDirection.z = 0.0f;
				const float SteerLength{SteerDirection.Length()};
				if (SteerLength > 0.001f) {
					SteerDirection = SteerDirection / SteerLength;
				} else {
					SteerDirection = FVector{GoalDir.y, -GoalDir.x, 0.0f} * mAvoidanceSide;
				}

				const float Deceleration{std::min(Movement.GetMaxAcceleration(), Movement.GetBrakingDecelerationWalking())};
				const float Speed{Deceleration > 0.0f ? std::sqrt(2.0f * Deceleration * Distance) : MaxSpeed};
				Movement.AddWalkingInput(SteerDirection * std::min(Speed / MaxSpeed, 1.0f));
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
		mAvoidanceSide = 1.0f;
		mAvoidanceFlipTimer = 0.0f;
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
