#pragma once

#include "Engine/APlayerController.h"
#include "ALocalNetworkPlayerController.generated.h"

namespace Engine {
    class ACameraActor;
}

namespace Game {

    UCLASS()
    class ALocalNetworkPlayerController final : public Engine::APlayerController {
        GENERATED_BODY()

    public:
        ALocalNetworkPlayerController();

    public:
        bool InitializeCamera();
        bool PossessReplicatedPawn(Engine::APawn& Pawn);
        void UnPossessReplicatedPawn();
        void Input(const Core::FInput& Input, float DeltaTime) override;

        const FVector& GetMoveDirection() const;
        bool ConsumeJumpInput();

    private:
        void UpdateCamera();

    private:
        CoreUObject::TObjectRef<Engine::ACameraActor> mCamera{};
        FVector mMoveDirection{};
        bool mHasPossessedPawn{};
        bool mPendingJump{};
    };

}
