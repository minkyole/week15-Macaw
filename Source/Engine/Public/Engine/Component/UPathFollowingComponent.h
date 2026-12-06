#pragma once

#include "Core/Math/FVector.h"
#include "CoreUObject/TObjectRef.h"
#include "Engine/Component/UActorComponent.h"
#include "UPathFollowingComponent.generated.h"

namespace Engine {

	class AActor;
	class ACharacter;
	class FPrimitiveDrawInterface;
	class UCharacterMovementComponent;

	enum class EPathFollowingStatus : Uint8 {
		Idle,
		Moving,
		Arrived,
		Blocked
	};

	UCLASS()
	class UPathFollowingComponent final : public Engine::UActorComponent {
		GENERATED_BODY()

	public:
		UPathFollowingComponent();

	public:
		bool RequestMove(Engine::ACharacter& Character, const FVector& Goal);
		bool RequestMove(Engine::UCharacterMovementComponent& Movement, const FVector& Goal);
		Engine::EPathFollowingStatus Advance(Engine::ACharacter& Character, float DeltaTime);
		Engine::EPathFollowingStatus Advance(Engine::UCharacterMovementComponent& Movement, float DeltaTime);
		void CancelMove();
		bool HasActivePath() const;

		void DrawMovementPath(Engine::FPrimitiveDrawInterface& DrawInterface, float Thickness) const;

	private:
		CoreUObject::TObjectRef<Engine::AActor> mMovingActor{};
		Core::TArray<FVector> mPoints{};
		Index_t mPointIndex{};
		float mBestDistance{};
		float mTimeWithoutProgress{};
		FVector mSmoothedAvoidance{};
		float mAvoidanceSide{1.0f};
		float mAvoidanceFlipTimer{};
	};

}
