#include "Engine/Component/UPathFollowingComponent.h"

#include "CoreUObject/Reflection/Cast.h"
#include "Engine/ACharacter.h"
#include "Engine/Component/UCapsuleComponent.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/FPrimitiveDrawInterface.h"
#include "Engine/Navigation/UNavigationSystem.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Engine {

	namespace {
		constexpr float CornerRadius{0.08f};
		constexpr float AcceptanceRadius{0.15f};
		constexpr float HeightTolerance{0.45f};
		constexpr float ProgressDistance{0.025f};
		constexpr float BlockedTime{1.0f};

		FVector GetFeetLocation(const Engine::UCapsuleComponent& Capsule) {
			return Capsule.GetWorldMatrix().TransformPosition({}) - FVector{0.0f, 0.0f, Capsule.GetScaledCapsuleHalfHeight().GetBase()};
		}

		const UCapsuleComponent* FindCapsule(const AActor& Actor) {
			const auto* Character{CoreUObject::Cast<ACharacter>(&Actor)};
			return Character != nullptr ? Character->GetCapsuleComponent()
				: CoreUObject::Cast<UCapsuleComponent>(Actor.GetRootComponent());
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
		if (Capsule == nullptr || Actor->GetWorld() == nullptr) {
			CancelMove();
			return Engine::EPathFollowingStatus::Blocked;
		}

		mMovingActor = CoreUObject::MakeObjectRef(Actor);
		const FVector FeetLocation{GetFeetLocation(*Capsule)};
		for (; mPointIndex < mPoints.size(); ++mPointIndex) {
			const FVector Offset{mPoints[mPointIndex] - FeetLocation};
			const FVector Direction{Offset.x, Offset.y, 0.0f};
			const float Distance{Direction.Length()};
			const float Radius{mPointIndex + 1 == mPoints.size() ? AcceptanceRadius : CornerRadius};
			if (Distance <= Radius && std::abs(Offset.z) <= HeightTolerance) {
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

			if (mTimeWithoutProgress >= BlockedTime) {
				CancelMove();
				return Engine::EPathFollowingStatus::Blocked;
			}

			const float MaxSpeed{Movement.GetMaxWalkSpeed()};
			if (Distance > 0.0f && MaxSpeed > 0.0f) {
				const float Deceleration{std::min(Movement.GetMaxAcceleration(), Movement.GetBrakingDecelerationWalking())};
				const float Speed{Deceleration > 0.0f ? std::sqrt(2.0f * Deceleration * Distance) : MaxSpeed};
				Movement.AddWalkingInput((Direction / Distance) * std::min(Speed / MaxSpeed, 1.0f));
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
