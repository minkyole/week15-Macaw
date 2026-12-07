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
    public:
        struct FReceivedChat {
            Game::FChatMessage mMessage{};
            std::chrono::steady_clock::time_point mReceivedAt{};
        };

    private:
        struct FPawnChannel {
            CoreUObject::TObjectRef<Engine::APawn> mPawn{};
            Uint64 mPlayerId{};
            Core::FGuid mPawnId{Core::FGuid::Null()};
            Game::FPawnMovementState mServerMovement{};
            FVector mMeshTranslationOffset{};
            FQuat mMeshRotationOffset{};
            float mRemainingExtrapolationTime{};
            bool mHasMovementUpdate{true};
        };

        struct FPendingMove {
            Game::FPlayerMove mMove{};
            std::optional<Engine::FCharacterMoveState> mPredictedState{};
        };

    public:
        bool Start(Engine::UWorld& World, const Game::FPlayerControllerState& State);
        bool Tick(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime, Core::FString& TravelOffer, Core::FString& Error);
        std::optional<Uint8> GetLobbyState() const;
        const Core::FString& GetRoomNotice() const;
        const Core::FString& GetLoadingRole() const { return mLoadingRole; }
        void ClearLoadingRole() { mLoadingRole.clear(); }
        bool IsTravelPending() const { return mTravelPending; }
        void BeginTravel() { mTravelPending = true; }

        const std::deque<Game::FClientSession::FReceivedChat>& GetChatHistory() const;
        void ClearChatHistory();

    private:
        bool ApplyPawnBunch(Engine::UWorld& World, const Game::FPawnBunch& Bunch);
        bool OpenPawnChannel(Engine::UWorld& World, const Game::FPawnBunch& Bunch);
        bool ApplyPlayerControllerState(const Game::FPlayerControllerState& State);
        bool ReconcileOwnerMove(const Game::FOwnerMoveState& State);
        void ResetPrediction();
        void PredictMove(Game::FClientSession::FPendingMove& Move, Engine::UCharacterMovementComponent& Movement);
        void UpdateTransforms(float DeltaTime);
        void UpdateRemoteTransform(Engine::APawn& Pawn, Game::FClientSession::FPawnChannel& Channel, float DeltaTime);
        void TickPresentation(Engine::UWorld& World, float DeltaTime);
        bool TickGamePresentation(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime);
        bool SendPlayerMove(Game::FNetConnection& Connection, float DeltaTime);
        bool RecordPlayerMove(Engine::APlayerController& Controller, Game::FPlayerMove& Move);
        bool FlushPlayerMoves(Game::FNetConnection& Connection);

    private:
        std::unordered_map<Uint32, Game::FClientSession::FPawnChannel> mPawnChannels{};
        CoreUObject::TObjectRef<Engine::APlayerController> mLocalPlayerController{};
        std::chrono::steady_clock::time_point mNextMoveTime{};
        std::chrono::steady_clock::time_point mMoveBatchDeadline{};
        std::optional<Uint64> mLastPawnBunchTime{};
        std::optional<Game::FOwnerMoveState> mLastOwnerMoveState{};
        std::deque<Game::FClientSession::FPendingMove> mPendingMoves{};
        Core::TArray<Game::FPlayerMove> mUnsentMoves{};
        Core::FString mGameSnapshot{};
        Core::FString mRoomNotice{};
        Core::FString mLoadingRole{};
        std::deque<Game::FClientSession::FReceivedChat> mChatHistory{};
        bool mTravelPending{};
        std::optional<Uint8> mLobbyState{};
        FVector mLastMoveDirection{};
        FVector mOwnerPresentationOffset{};
        Core::FGuid mServerControllerId{Core::FGuid::Null()};
        Uint32 mOwnedPawnChannelId{};
        Uint32 mLastPawnChannelId{};
        Uint32 mLastRecordedMove{};
        Uint32 mLastSentMove{};
        float mMoveAccumulator{};
        bool mHasPredictionPhysics{};
        bool mLastMoveSprint{};
        bool mGamePresentationStarted{};
    };

}
