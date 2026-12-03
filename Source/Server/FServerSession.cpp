#include "FServerSession.h"
#include "GameRuntime.h"
#include "Network/NetProtocol.h"
#include "Core/Log/Log.h"
#include "Engine/AGameMode.h"
#include "Engine/APawn.h"
#include "Engine/APlayerController.h"
#include "Engine/Engine.h"
#include "Engine/FWorldContext.h"
#include "Engine/UWorld.h"

#include <format>

namespace Game {

    namespace {
        DEFINE_LOG_CATEGORY_STATIC(LogServerSession, Log, All);
        constexpr std::size_t MaxConnections{16};
        constexpr std::chrono::seconds HandshakeTimeout{60};
    }

    FServerSession::FServerSession(Engine::UEngine& Engine, const Engine::FProject& Project)
        : mEngine{Engine},
          mProject{Project} {
    }

    FServerSession::~FServerSession() {
        for (auto& Peer : mPeers) {
            RemovePlayer(Peer);
        }
    }

    bool FServerSession::Listen(const Game::FLaunchOptions& Options, Core::FString& Error) {
        if (!RefreshMap(Error) || !mDriver.Listen(Options.mHost, Options.mPort, Error)) {
            return false;
        }

        const std::uint16_t Port{GetListenPort()};
        if (Port == 0) {
            Error = "Cannot determine the listening port.";
            return false;
        }
        MACAW_LOG(LogServerSession, Log, "Listening on {}:{} (TCP).", Options.mHost, Port);
        return true;
    }

    std::uint16_t FServerSession::GetListenPort() const {
        return mDriver.GetListenPort();
    }

    bool FServerSession::Tick(Core::FString& Error) {
        Engine::UWorld* World{mEngine.GetWorld()};
        if (World == nullptr) {
            Error = "Cannot process connections without a server world.";
            return false;
        }
        if (mGeneration != mEngine.GetWorldGeneration()) {
            for (auto& Peer : mPeers) {
                RemovePlayer(Peer);
            }
            mPeers.clear();
            if (!RefreshMap(Error)) {
                return false;
            }
            MACAW_LOG(LogServerSession, Log, "Server map changed. Listening for new connections.");
        }

        for (std::size_t Index{}; Index < MaxConnections; ++Index) {
            auto Connection{mDriver.Accept()};
            if (Connection == nullptr) {
                break;
            }
            if (mPeers.size() < MaxConnections) {
                FPeer& Peer{mPeers.emplace_back()};
                Peer.mConnection = std::move(Connection);
                Peer.mDeadline = std::chrono::steady_clock::now() + HandshakeTimeout;
            }
        }

        for (auto Position{mPeers.begin()}; Position != mPeers.end();) {
            if (PollPeer(*Position, *World)) {
                ++Position;
            } else {
                RemovePlayer(*Position);
                Position = mPeers.erase(Position);
            }
        }
        return true;
    }

    bool FServerSession::RefreshMap(Core::FString& Error) {
        const Engine::FWorldContext* Context{mEngine.GetWorldContext()};
        if (Context == nullptr) {
            Error = "Cannot describe the current server map.";
            return false;
        }

        mMapOffer = Game::DescribeNetMap(mProject, Context->GetTransitionState().mCurrentScenePath, Error);
        mGeneration = mEngine.GetWorldGeneration();
        return !mMapOffer.empty();
    }

    bool FServerSession::PollPeer(FPeer& Peer, Engine::UWorld& World) {
        if (!Peer.mConnection->Poll()) {
            return false;
        }
        if (Peer.mState == EState::Closing) {
            return Peer.mConnection->HasPendingSend() && std::chrono::steady_clock::now() < Peer.mDeadline;
        }
        if (Peer.mState != EState::Joined && std::chrono::steady_clock::now() >= Peer.mDeadline) {
            return Reject(Peer, "Connection handshake timed out.");
        }

        Game::FNetMessage Message{};
        while (Peer.mConnection->Read(Message)) {
            if (!HandleMessage(Peer, World, Message)) {
                return false;
            }
            if (Peer.mState == EState::Closing) {
                break;
            }
        }
        return true;
    }

    bool FServerSession::HandleMessage(FPeer& Peer, Engine::UWorld& World, const Game::FNetMessage& Message) {
        if (Peer.mState == EState::AwaitHello && Message.mType == Game::ENetMessage::Hello) {
            if (Message.mPayload != Game::NetProtocolVersion) {
                return Reject(Peer, "Network protocol version mismatch.");
            }
            Peer.mState = EState::AwaitReady;
            Peer.mDeadline = std::chrono::steady_clock::now() + HandshakeTimeout;
            return Peer.mConnection->Queue(Game::ENetMessage::Welcome, mMapOffer);
        }
        if (Peer.mState != EState::AwaitReady || Message.mType != Game::ENetMessage::Ready) {
            return Reject(Peer, "Unexpected connection message.");
        }
        if (Message.mPayload != mMapOffer) {
            return Reject(Peer, "Client map does not match the server map.");
        }

        Engine::AGameMode* Mode{World.GetAuthGameMode()};
        Engine::APlayerController* Controller{Mode != nullptr ? Mode->Login() : nullptr};
        Peer.mController = Controller;
        const Engine::APawn* Pawn{Controller != nullptr ? Controller->GetPawn() : nullptr};
        if (Pawn == nullptr) {
            return Reject(Peer, "The server could not spawn a player.");
        }

        Peer.mPlayerId = ++mLastPlayerId;
        Peer.mState = EState::Joined;
        const auto PawnId{Pawn->GetGuid().ToString()};
        MACAW_LOG(LogServerSession, Log, "Player {} joined with controller {} and pawn {}.", Peer.mPlayerId, Controller->GetGuid().ToString(), PawnId);
        return Peer.mConnection->Queue(Game::ENetMessage::Joined, std::format("{}\n{}", Peer.mPlayerId, PawnId));
    }

    bool FServerSession::Reject(FPeer& Peer, std::string_view Reason) {
        Peer.mState = EState::Closing;
        Peer.mDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
        return Peer.mConnection->Queue(Game::ENetMessage::Rejected, Reason);
    }

    void FServerSession::RemovePlayer(FPeer& Peer) {
        Engine::APlayerController* Controller{Peer.mController.Get()};
        if (Controller != nullptr) {
            Engine::UWorld* World{Controller->GetWorld()};
            if (World != nullptr) {
                if (Engine::AGameMode* Mode{World->GetAuthGameMode()}) {
                    Mode->Logout(Controller);
                }
            }
            Peer.mController = {};
        }
        if (Peer.mPlayerId != 0) {
            MACAW_LOG(LogServerSession, Log, "Player {} disconnected.", Peer.mPlayerId);
        }
    }

}
