#pragma once

#include "CoreUObject/TObjectRef.h"
#include "Network/NetProtocol.h"

#include <chrono>
#include <deque>
#include <optional>
#include <unordered_map>

namespace Core {
    class FInput;
}

namespace Engine {
    class APawn;
    class APlayerController;
    class UCharacterMovementComponent;
    class UWorld;
}

namespace Game {

    class FNetConnection;

    class FClientSession {
    private:
        struct FPawnChannel {
            CoreUObject::TObjectRef<Engine::APawn> mPawn{};
            Uint64 mPlayerId{};
            Core::FGuid mPawnId{Core::FGuid::Null()};
            Game::FPawnMovementState mServerMovement{};
            FVector mVisualLocation{};
            FQuat mVisualRotation{};
        };

        struct FPendingMove {
            Game::FPlayerMove mMove{};
            std::optional<Engine::FCharacterMoveState> mPredictedState{};
        };

    public:
        bool Start(Engine::UWorld& World, const Game::FPlayerControllerState& State);
        bool Tick(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime, Core::FString& Error);

    private:
        bool ApplyPawnBunch(Engine::UWorld& World, const Game::FPawnBunch& Bunch);
        bool OpenPawnChannel(Engine::UWorld& World, const Game::FPawnBunch& Bunch);
        bool ApplyPlayerControllerState(const Game::FPlayerControllerState& State);
        bool ReconcileOwnerMove(const Game::FOwnerMoveState& State);
        void ResetPrediction();
        void PredictMove(Game::FClientSession::FPendingMove& Move, Engine::UCharacterMovementComponent& Movement, bool AllowPrediction);
        void UpdateTransforms(float DeltaTime);
        void TickPresentation(Engine::UWorld& World, float DeltaTime);
        bool SendPlayerMove(Game::FNetConnection& Connection, float DeltaTime);
        bool RecordPlayerMove(Engine::APlayerController& Controller, Game::FPlayerMove& Move);
        bool FlushPlayerMoves(Game::FNetConnection& Connection);

    private:
        std::unordered_map<Uint32, Game::FClientSession::FPawnChannel> mPawnChannels{};
        CoreUObject::TObjectRef<Engine::APlayerController> mLocalPlayerController{};
        std::chrono::steady_clock::time_point mNextMoveTime{};
        std::chrono::steady_clock::time_point mMoveBatchDeadline{};
        std::optional<Uint64> mLastSnapshotTime{};
        std::optional<Game::FOwnerMoveState> mLastOwnerMoveState{};
        std::deque<Game::FClientSession::FPendingMove> mPendingMoves{};
        Core::TArray<Game::FPlayerMove> mUnsentMoves{};
        FVector mLastMoveDirection{};
        FVector mOwnerPresentationOffset{};
        Core::FGuid mServerControllerId{Core::FGuid::Null()};
        Uint32 mOwnedPawnChannelId{};
        Uint32 mLastPawnChannelId{};
        Uint32 mLastRecordedMove{};
        Uint32 mLastSentMove{};
        Uint32 mLastJumpMove{};
        float mMoveAccumulator{};
        bool mHasPredictionPhysics{};
        bool mLastMoveSprint{};
    };

}
