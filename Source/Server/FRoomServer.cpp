#include "FRoomServer.h"

#include "GameRuntime.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Core/Log/Log.h"
#include "Engine/Engine.h"
#include "Engine/FProject.h"
#include "Engine/FWorldContext.h"
#include "Engine/UGameInstance.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <charconv>
#include <utility>

namespace Game {

    namespace {
        DEFINE_LOG_CATEGORY_STATIC(LogRoomServer, Log, All);
        constexpr std::size_t MaxBrowserConnections{64};
        constexpr std::size_t MaxAcceptsPerFrame{16};
        constexpr std::chrono::seconds BrowserHandshakeTimeout{10};
        constexpr std::chrono::seconds BrowserCloseTimeout{2};
        constexpr float RoomLoadBudgetMilliseconds{4.0f};
    }

    FRoomServer::FRoomServer(Engine::UEngine& Engine, Engine::FProject& Project)
        : mEngine(Engine),
          mProject(Project) {
    }

    FRoomServer::~FRoomServer() {
        for (auto& Room : mRooms) {
            CloseRoom(Room);
        }
    }

    bool FRoomServer::Listen(const Game::FLaunchOptions& Options, const Core::FString& Scene, Core::FString& Error) {
        const auto& LobbyScene{mProject.GetMultiplayerLobbyScene()};
        mMatchScene = Scene == LobbyScene ? mProject.ResolveMultiplayerScene({}) : Scene;
        if (mMatchScene == LobbyScene || Game::DescribeNetMap(mProject, mMatchScene, Error).empty()) {
            if (Error.empty()) {
                Error = "The room lobby requires a separate multiplayer game scene.";
            }
            return false;
        }
        if (!LobbyScene.empty() && Game::DescribeNetMap(mProject, LobbyScene, Error).empty()) {
            return false;
        }
        mScene = LobbyScene.empty() ? Scene : LobbyScene;
        mScenePath = mProject.GetAssets()->ResolvePath(Core::FilePath::FromUtf8(mScene), Error);
        if (mScenePath.empty() || !mDriver.Listen(Options.mHost, Options.mPort, Error)) {
            return false;
        }

        const auto Port{GetListenPort()};
        if (Port == 0) {
            Error = "Cannot determine the room server's listening port.";
            return false;
        }
        MACAW_LOG(LogRoomServer, Log, "Room server listening on {}:{} (TCP). Room map: {}. Game map: {}.", Options.mHost, Port, mScene, mMatchScene);
        return true;
    }

    std::uint16_t FRoomServer::GetListenPort() const {
        return mDriver.GetListenPort();
    }

    void FRoomServer::Tick(float DeltaTime) {
        std::erase_if(mRooms, [this, DeltaTime](FRoom& Room) {
            Core::FString Error{};
            if (Room.mSession->Tick(DeltaTime, Error) && Room.mSession->HasConnections()) {
                return false;
            }
            if (!Error.empty()) {
                MACAW_LOG(LogRoomServer, Warning, "Room {}: {}", Room.mId, Error);
            }
            CloseRoom(Room);
            return true;
        });

        for (std::size_t Index{}; Index < MaxAcceptsPerFrame && mPeers.size() < MaxBrowserConnections; ++Index) {
            auto Connection{mDriver.Accept()};
            if (Connection == nullptr) {
                break;
            }
            mPeers.push_back({std::move(Connection), std::chrono::steady_clock::now() + BrowserHandshakeTimeout});
        }
        for (auto Position{mPeers.begin()}; Position != mPeers.end();) {
            if (PollPeer(*Position)) {
                ++Position;
            } else {
                Position = mPeers.erase(Position);
            }
        }

        auto Loading{std::ranges::find_if(mPeers, [](const FPeer& Peer) {
            return Peer.mRoomLoad != nullptr;
        })};
        if (Loading == mPeers.end()) {
            Loading = std::ranges::find_if(mPeers, [](const FPeer& Peer) {
                return !Peer.mPendingRoomName.empty();
            });
        }
        if (Loading != mPeers.end() && (!AdvanceRoomLoad(*Loading) || Loading->mConnection == nullptr)) {
            mPeers.erase(Loading);
        }
    }

    void FRoomServer::FinishFrame() {
        std::erase_if(mRooms, [this](FRoom& Room) {
            Core::FString Error{};
            Engine::FWorldHandle Replacement{};
            if (auto* World{mEngine.GetWorld(Room.mWorld)}; World != nullptr && Room.mSession->ShouldReturnToLobby()) {
                World->OpenScene(mScene);
            }
            const bool SceneChanged{mEngine.ProcessSceneTransition(Room.mWorld, Replacement, Error, false)};
            const auto* World{mEngine.GetWorld(Room.mWorld)};
            if (World != nullptr && World->GetPlayState() != Engine::EWorldPlayState::Stopped) {
                if (SceneChanged && Room.mSession->Travel(Replacement, Error)) {
                    Room.mWorld = Replacement;
                    return false;
                }
                if (!SceneChanged) {
                    if (!Error.empty()) {
                        MACAW_LOG(LogRoomServer, Warning, "Room {}: {}", Room.mId, Error);
                        Room.mSession->CancelTravel();
                    }
                    if (Room.mSession->ReplicatePawns(Error)) {
                        return false;
                    }
                }
            }
            if (!Error.empty()) {
                MACAW_LOG(LogRoomServer, Warning, "Room {}: {}", Room.mId, Error);
            }
            CloseRoom(Room);
            return true;
        });
    }

    bool FRoomServer::PollPeer(FPeer& Peer) {
        if (!Peer.mConnection->Poll()) {
            return false;
        }

        const auto Now{std::chrono::steady_clock::now()};
        if (Peer.mState == EPeerState::Closing) {
            return Peer.mConnection->HasPendingSend() && Now < Peer.mDeadline;
        }
        if (Peer.mState == EPeerState::AwaitHello && Now >= Peer.mDeadline) {
            return false;
        }

        Game::FNetMessage Message{};
        if (!Peer.mConnection->Read(Message)) {
            return true;
        }
        if (Peer.mState == EPeerState::AwaitHello) {
            if (Message.mType != Game::ENetMessage::Hello || Message.mPayload != Game::NetProtocolVersion) {
                Peer.mState = EPeerState::Closing;
                Peer.mDeadline = Now + BrowserCloseTimeout;
                return Peer.mConnection->Queue(Game::ENetMessage::Rejected, "Network protocol version mismatch.");
            }
            Peer.mState = EPeerState::Browsing;
            return SendRoomList(Peer);
        }

        return Peer.mPendingRoomName.empty() && HandleRequest(Peer, Message) && Peer.mConnection != nullptr;
    }

    bool FRoomServer::HandleRequest(FPeer& Peer, const Game::FNetMessage& Message) {
        switch (Message.mType) {
        case Game::ENetMessage::ListRooms:
            return Message.mPayload.empty() && SendRoomList(Peer);
        case Game::ENetMessage::CreateRoom:
            return RequestRoom(Peer, Message.mPayload);
        case Game::ENetMessage::JoinRoom:
            return JoinRoom(Peer, Message.mPayload);
        default:
            return false;
        }
    }

    bool FRoomServer::SendRoomList(FPeer& Peer) const {
        Core::TArray<Game::FRoomInfo> Rooms{};
        Rooms.reserve(mRooms.size());
        for (const auto& Room : mRooms) {
            Rooms.push_back({Room.mId, Room.mName, static_cast<Uint8>(Room.mSession->GetPlayerCount()), !Room.mSession->IsJoinable()});
        }
        return Peer.mConnection->Queue(Game::ENetMessage::RoomList, Game::EncodeRoomList(Rooms));
    }

    bool FRoomServer::RequestRoom(FPeer& Peer, const Core::FString& Name) {
        if (!Game::IsValidRoomName(Name)) {
            return Peer.mConnection->Queue(Game::ENetMessage::RoomError, "방 이름을 입력해 주세요. 방 이름은 UTF-8 기준 최대 96바이트입니다.");
        }
        const auto PendingRooms{std::ranges::count_if(mPeers, [](const FPeer& Candidate) {
            return !Candidate.mPendingRoomName.empty();
        })};
        if (mRooms.size() + static_cast<std::size_t>(PendingRooms) >= Game::MaxNetworkRooms) {
            return Peer.mConnection->Queue(Game::ENetMessage::RoomError, "서버에 방이 가득 찼습니다.");
        }
        if (std::ranges::find(mRooms, Name, &FRoom::mName) != mRooms.end() || std::ranges::find(mPeers, Name, &FPeer::mPendingRoomName) != mPeers.end()) {
            return Peer.mConnection->Queue(Game::ENetMessage::RoomError, "같은 이름의 방이 이미 있습니다.");
        }

        Peer.mPendingRoomName = Name;
        return true;
    }

    bool FRoomServer::AdvanceRoomLoad(FPeer& Peer) {
        if (Peer.mRoomLoad == nullptr) {
            Peer.mRoomLoad = std::make_unique<Engine::FSceneLoadJob>();
            Peer.mRoomLoad->Start(mScenePath, &mProject, mProject.GetAssets(), &mEngine.GetPhysicsRuntime(), nullptr, Engine::EWorldType::Game);
        }

        Peer.mRoomLoad->Step(RoomLoadBudgetMilliseconds);
        if (Peer.mRoomLoad->IsActive()) {
            return true;
        }

        Core::FString Error{};
        if (Peer.mRoomLoad->IsReady() && OpenRoom(Peer, Error)) {
            return true;
        }
        if (Error.empty()) {
            Error = Peer.mRoomLoad->GetError();
        }
        MACAW_LOG(LogRoomServer, Warning, "Cannot open room '{}'. {}", Peer.mPendingRoomName, Error);
        Peer.mPendingRoomName.clear();
        Peer.mRoomLoad.reset();
        return Peer.mConnection->Queue(Game::ENetMessage::RoomError, "방을 열 수 없습니다. 서버의 맵 설정을 확인해 주세요.");
    }

    bool FRoomServer::OpenRoom(FPeer& Peer, Core::FString& Error) {
        auto Context{Peer.mRoomLoad->TakeContext()};
        Context->GetTransitionState().mCurrentScenePath = mScene;
        if (!Context->SetNetMode(Engine::ENetMode::DedicatedServer)) {
            Error = "Cannot set the room world network mode.";
            return false;
        }

        const auto Handle{mEngine.RegisterWorld(std::move(Context))};
        auto* World{mEngine.GetWorld(Handle)};
        auto Session{std::make_unique<Game::FServerSession>(mEngine, mProject)};
        Session->ConfigureLobby(mProject.GetMultiplayerLobbyScene(), mMatchScene);
        if (World != nullptr && !mProject.GetMultiplayerLobbyScene().empty()) {
            World->GetGameInstance()->SetSessionValue("Macaw.MultiplayerLobbyScene", mProject.GetMultiplayerLobbyScene());
        }
        if (World == nullptr || !World->BeginPlay() || !Session->Start(Handle, Error) || !Session->Admit(Peer.mConnection, Error)) {
            Session.reset();
            if (Handle.IsValid()) {
                mEngine.DestroyWorld(Handle);
            }
            return false;
        }

        const auto Id{++mLastRoomId};
        mRooms.push_back({Id, std::move(Peer.mPendingRoomName), Handle, std::move(Session)});
        MACAW_LOG(LogRoomServer, Log, "Room {} '{}' opened.", Id, mRooms.back().mName);
        return true;
    }

    bool FRoomServer::JoinRoom(FPeer& Peer, std::string_view Payload) {
        Uint32 Id{};
        if (Payload.empty()) {
            return Peer.mConnection->Queue(Game::ENetMessage::RoomError, "입장할 방을 선택해 주세요.");
        }
        const char* End{Payload.data() + Payload.size()};
        const auto Result{std::from_chars(Payload.data(), End, Id)};
        if (Result.ec != std::errc{} || Result.ptr != End) {
            return false;
        }

        const auto Room{std::ranges::find(mRooms, Id, &FRoom::mId)};
        if (Room == mRooms.end()) {
            return Peer.mConnection->Queue(Game::ENetMessage::RoomError, "이미 닫힌 방입니다. 목록을 새로고침해 주세요.");
        }
        Core::FString Error{};
        return Room->mSession->Admit(Peer.mConnection, Error) || Peer.mConnection->Queue(Game::ENetMessage::RoomError, Error);
    }

    void FRoomServer::CloseRoom(FRoom& Room) {
        Room.mSession.reset();
        mEngine.DestroyWorld(Room.mWorld);
        MACAW_LOG(LogRoomServer, Log, "Room {} '{}' closed.", Room.mId, Room.mName);
    }

}
