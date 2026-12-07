#pragma once

#include "CoreUObject/TObjectRef.h"
#include "Engine/FWorldHandle.h"
#include "Network/NetProtocol.h"
#include "Network/NetTransport.h"

#include <chrono>
#include <deque>
#include <optional>
#include <vector>

namespace Engine {
    class APawn;
    class APlayerController;
    class FProject;
    class UCharacterMovementComponent;
    class UEngine;
    class UWorld;
}

namespace Game {

    struct FLaunchOptions;

    class FServerSession {
    private:
        enum class EState : Uint8 {
            AwaitHello,
            AwaitReady,
            Joined,
            Closing
        };

        struct FPawnChannel {
            Uint32 mId{};
            Uint64 mPlayerId{};
            Core::FGuid mPawnId{Core::FGuid::Null()};
            Game::FPawnMovementState mLastSentMovement{};
        };

        struct FQueuedPlayerMove {
            Game::FPlayerMove mMove{};
            std::chrono::steady_clock::time_point mReceivedAt{};
        };

        struct FPeer {
            std::unique_ptr<Game::FNetConnection> mConnection{};
            CoreUObject::TObjectRef<Engine::APlayerController> mController{};
            std::chrono::steady_clock::time_point mDeadline{};
            std::chrono::steady_clock::time_point mLastMoveTime{};
            std::chrono::steady_clock::time_point mNextGameSnapshot{};
            std::chrono::steady_clock::time_point mActionWindowEnd{};
            std::chrono::steady_clock::time_point mChatWindowEnd{};
            Game::FPlayerMove mMove{};
            CoreUObject::TObjectRef<Engine::UCharacterMovementComponent> mNetworkMovement{};
            std::deque<Game::FServerSession::FQueuedPlayerMove> mPendingMoves{};
            Uint32 mLastReceivedMove{};
            Uint32 mAcknowledgedMove{};
            Uint32 mActionsInWindow{};
            Uint32 mChatMessagesInWindow{};
            Game::FServerSession::EState mState{Game::FServerSession::EState::AwaitHello};
            Uint64 mPlayerId{};
            Core::FString mNickname{};
            Core::TArray<Game::FServerSession::FPawnChannel> mPawnChannels{};
            Uint32 mNextPawnChannelId{1};
            Uint32 mReplicatedPawnChannelId{};
            std::optional<Uint8> mLastLobbyState{};
        };

    public:
        FServerSession(Engine::UEngine& Engine, const Engine::FProject& Project);
        ~FServerSession();
        FServerSession(const FServerSession&) = delete;
        FServerSession& operator=(const FServerSession&) = delete;

    public:
        bool Start(Engine::FWorldHandle World, Core::FString& Error);
        bool Listen(const Game::FLaunchOptions& Options, Core::FString& Error);
        std::uint16_t GetListenPort() const;
        std::size_t GetPlayerCount() const;
        bool HasConnections() const;
        bool IsJoinable() const;
        bool ShouldReturnToLobby() const;
        void ConfigureLobby(const Core::FString& LobbyScene, const Core::FString& MatchScene);
        bool Travel(Engine::FWorldHandle World, Core::FString& Error);
        void CancelTravel();
        bool Admit(std::unique_ptr<Game::FNetConnection>& Connection, Core::FString& Error);

        bool Tick(float DeltaTime, Core::FString& Error);
        bool ReplicatePawns(Core::FString& Error);

    private:
        bool RefreshMap(Core::FString& Error);
        bool OfferLogin(Game::FServerSession::FPeer& Peer, const Engine::UWorld& World, Core::FString& Error);
        Uint64 GetRoomHost() const;
        bool CanStartMatch() const;
        bool ReplicatePeerPawns(Game::FServerSession::FPeer& Peer, std::span<const Game::FPawnState> Pawns, Uint64 ServerTimeMicroseconds, Core::FString& Error);
        bool PollPeer(Game::FServerSession::FPeer& Peer, Engine::UWorld& World);
        bool HandleMessage(Game::FServerSession::FPeer& Peer, Engine::UWorld& World, const Game::FNetMessage& Message);
        bool HandleGameAction(Game::FServerSession::FPeer& Peer, Engine::UWorld& World, std::string_view Payload);
        void HandleChat(Game::FServerSession::FPeer& Peer, std::string_view Text);
        bool ReplicateGame(Game::FServerSession::FPeer& Peer, Engine::UWorld& World);
        bool CompleteLogin(Game::FServerSession::FPeer& Peer, Engine::UWorld& World);
        Engine::APawn* GetPawnForMove(const Game::FServerSession::FPeer& Peer, Uint32 PawnChannelId) const;
        void ExpirePlayerMoves(Game::FServerSession::FPeer& Peer, std::size_t Steps);
        void ApplyPlayerMove(Game::FServerSession::FPeer& Peer, std::size_t Steps);
        bool Reject(Game::FServerSession::FPeer& Peer, std::string_view Reason);
        void RemovePlayer(Game::FServerSession::FPeer& Peer);

    private:
        Engine::UEngine& mEngine;
        const Engine::FProject& mProject;
        Game::FNetDriver mDriver{};
        Engine::FWorldHandle mWorldHandle{};
        std::vector<Game::FServerSession::FPeer> mPeers{};
        std::chrono::steady_clock::time_point mPawnSnapshotOrigin{};
        std::chrono::steady_clock::time_point mNextPawnSnapshot{};
        Core::FString mMapOffer{};
        Core::FString mLobbyScene{};
        Core::FString mMatchScene{};
        Uint64 mGeneration{};
        Uint64 mLastPlayerId{};
        float mMoveAccumulator{};
        bool mHasLocalPlayer{};
        bool mHasLuaNetworkGame{};
        bool mIsLobby{};
        bool mMatchStarting{};
    };

}
