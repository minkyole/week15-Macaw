#pragma once

#include "Engine/FSceneLoadJob.h"
#include "Engine/FWorldHandle.h"
#include "Network/FServerSession.h"

namespace Game {

    class FRoomServer {
    private:
        enum class EPeerState : Uint8 {
            AwaitHello,
            Browsing,
            Closing
        };

        struct FPeer {
            std::unique_ptr<Game::FNetConnection> mConnection{};
            std::chrono::steady_clock::time_point mDeadline{};
            Game::FRoomServer::EPeerState mState{Game::FRoomServer::EPeerState::AwaitHello};
            Core::FString mPendingRoomName{};
            std::unique_ptr<Engine::FSceneLoadJob> mRoomLoad{};
        };

        struct FRoom {
            Uint32 mId{};
            Core::FString mName{};
            Engine::FWorldHandle mWorld{};
            std::unique_ptr<Game::FServerSession> mSession{};
        };

    public:
        FRoomServer(Engine::UEngine& Engine, Engine::FProject& Project);
        ~FRoomServer();
        FRoomServer(const FRoomServer&) = delete;
        FRoomServer& operator=(const FRoomServer&) = delete;

    public:
        bool Listen(const Game::FLaunchOptions& Options, const Core::FString& Scene, Core::FString& Error);
        std::uint16_t GetListenPort() const;
        void Tick(float DeltaTime);
        void FinishFrame();

    private:
        bool PollPeer(Game::FRoomServer::FPeer& Peer);
        bool HandleRequest(Game::FRoomServer::FPeer& Peer, const Game::FNetMessage& Message);
        bool SendRoomList(Game::FRoomServer::FPeer& Peer) const;
        bool RequestRoom(Game::FRoomServer::FPeer& Peer, const Core::FString& Name);
        bool AdvanceRoomLoad(Game::FRoomServer::FPeer& Peer);
        bool OpenRoom(Game::FRoomServer::FPeer& Peer, Core::FString& Error);
        bool JoinRoom(Game::FRoomServer::FPeer& Peer, std::string_view Payload);
        void CloseRoom(Game::FRoomServer::FRoom& Room);

    private:
        Engine::UEngine& mEngine;
        Engine::FProject& mProject;
        Game::FNetDriver mDriver{};
        std::vector<Game::FRoomServer::FPeer> mPeers{};
        std::vector<Game::FRoomServer::FRoom> mRooms{};
        Core::FString mScene{};
        Core::FString mMatchScene{};
        std::filesystem::path mScenePath{};
        Uint32 mLastRoomId{};
    };

}
