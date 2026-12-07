#include "FServerSession.h"
#include "GameRuntime.h"
#include "Network/NetProtocol.h"
#include "Core/Log/Log.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/UClass.h"
#include "Engine/ACharacter.h"
#include "Engine/AGameMode.h"
#include "Engine/APawn.h"
#include "Engine/APlayerController.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/FWorldContext.h"
#include "Engine/UGameInstance.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <utility>

namespace Game {

    namespace {
        DEFINE_LOG_CATEGORY_STATIC(LogServerSession, Log, All);
        constexpr std::chrono::seconds HandshakeTimeout{60};
        // 클라이언트는 에셋 준비와 게임 속 진입 인트로를 마친 뒤 Ready를 보냅니다(TTS 길이도 수용).
        constexpr std::chrono::seconds TravelTimeout{300};
        constexpr std::chrono::milliseconds MoveTimeout{350};
        constexpr std::chrono::milliseconds CharacterMoveHold{50};
        constexpr std::chrono::milliseconds MoveQueueLifetime{150};
        constexpr std::chrono::milliseconds GameSnapshotInterval{100};
        constexpr std::chrono::seconds GameActionWindow{1};
        constexpr Uint32 MaxGameActionsPerWindow{16};
        constexpr std::chrono::seconds ChatWindow{2};
        constexpr Uint32 MaxChatMessagesPerWindow{5};
        constexpr Uint64 HostPlayerId{1};

        Game::FPawnState CapturePawn(Uint64 PlayerId, const Engine::APawn& Pawn) {
            const auto* Movement{Game::FindNetworkCharacterMovement(&Pawn)};
            const Game::FPawnMovementState State{Pawn.GetActorTransform(), Movement != nullptr ? Movement->GetVelocity() : FVector{}, Movement != nullptr ? Movement->GetMovementMode() : Engine::EMovementMode::None};
            return {PlayerId, Pawn.GetGuid(), Pawn.GetClass()->GetName(), State};
        }

        bool PawnMovementMatches(const Game::FPawnMovementState& A, const Game::FPawnMovementState& B) {
            return A.mMode == B.mMode && A.mTransform.Equals(B.mTransform) && A.mVelocity.Equals(B.mVelocity);
        }
    }

    FServerSession::FServerSession(Engine::UEngine& Engine, const Engine::FProject& Project)
        : mEngine(Engine),
          mProject(Project) {
    }

    FServerSession::~FServerSession() {
        for (auto& Peer : mPeers) {
            RemovePlayer(Peer);
        }
    }

    bool FServerSession::Start(Engine::FWorldHandle World, Core::FString& Error) {
        mWorldHandle = World;
        if (!RefreshMap(Error)) {
            return false;
        }

        mHasLocalPlayer = mEngine.GetWorld(mWorldHandle)->GetNetMode() == Engine::ENetMode::ListenServer;
        mLastPlayerId = mHasLocalPlayer ? HostPlayerId : 0;
        mPawnSnapshotOrigin = std::chrono::steady_clock::now();
        mNextPawnSnapshot = mPawnSnapshotOrigin;
        return true;
    }

    bool FServerSession::Listen(const Game::FLaunchOptions& Options, Core::FString& Error) {
        if (!Start(mEngine.GetWorldHandle(), Error) || !mDriver.Listen(Options.mHost, Options.mPort, Error)) {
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

    std::size_t FServerSession::GetPlayerCount() const {
        return static_cast<std::size_t>(std::ranges::count_if(mPeers, [](const FPeer& Peer) {
            return Peer.mState == EState::AwaitReady || Peer.mState == EState::Joined;
        }));
    }

    bool FServerSession::HasConnections() const {
        return !mPeers.empty();
    }

    bool FServerSession::IsJoinable() const {
        return mLobbyScene.empty() || (mIsLobby && !mMatchStarting);
    }

    bool FServerSession::ShouldReturnToLobby() const {
        return !mLobbyScene.empty() && !mIsLobby && GetPlayerCount() == 1 && std::ranges::any_of(mPeers, [](const FPeer& Peer) {
            return Peer.mState == EState::Joined;
        });
    }

    void FServerSession::ConfigureLobby(const Core::FString& LobbyScene, const Core::FString& MatchScene) {
        mLobbyScene = LobbyScene;
        mMatchScene = MatchScene;
    }

    bool FServerSession::Travel(Engine::FWorldHandle World, Core::FString& Error) {
        if (mLobbyScene.empty()) {
            return false;
        }
        mWorldHandle = World;
        mMatchStarting = false;
        if (!RefreshMap(Error)) {
            return false;
        }

        const auto Now{std::chrono::steady_clock::now()};
        std::erase_if(mPeers, [&](FPeer& Peer) {
            if (Peer.mState != EState::Joined && (Peer.mState != EState::AwaitReady || Peer.mPlayerId == 0)) {
                return true;
            }
            auto Connection{std::move(Peer.mConnection)};
            const Uint64 PlayerId{Peer.mPlayerId};
            auto Nickname{std::move(Peer.mNickname)};
            Peer = {};
            Peer.mNickname = std::move(Nickname);
            Peer.mConnection = std::move(Connection);
            Peer.mPlayerId = PlayerId;
            Peer.mState = EState::AwaitReady;
            Peer.mDeadline = Now + TravelTimeout;
            return !Peer.mConnection->Queue(Game::ENetMessage::Travel, mMapOffer);
        });
        return HasConnections();
    }

    void FServerSession::CancelTravel() {
        mMatchStarting = false;
    }

    bool FServerSession::Admit(std::unique_ptr<Game::FNetConnection>& Connection, Core::FString& Error) {
        if (!IsJoinable()) {
            Error = "이미 게임이 시작된 방입니다.";
            return false;
        }
        if (mPeers.size() >= Game::MaxNetworkPlayers) {
            Error = "방이 가득 찼습니다.";
            return false;
        }

        const Engine::UWorld* World{mEngine.GetWorld(mWorldHandle)};
        if (World == nullptr) {
            Error = "방을 사용할 수 없습니다.";
            return false;
        }

        FPeer Peer{};
        Peer.mConnection = std::move(Connection);
        if (!OfferLogin(Peer, *World, Error)) {
            Connection = std::move(Peer.mConnection);
            return false;
        }

        mPeers.push_back(std::move(Peer));
        return true;
    }

    bool FServerSession::Tick(float DeltaTime, Core::FString& Error) {
        const bool Listening{GetListenPort() != 0};
        if (Listening && mGeneration != mEngine.GetWorldGeneration()) {
            for (auto& Peer : mPeers) {
                RemovePlayer(Peer);
            }
            mPeers.clear();
            mWorldHandle = mEngine.GetWorldHandle();
            if (!RefreshMap(Error)) {
                return false;
            }
            MACAW_LOG(LogServerSession, Log, "Server map changed. Listening for new connections.");
        }

        Engine::UWorld* World{mEngine.GetWorld(mWorldHandle)};
        if (World == nullptr) {
            Error = "Cannot process connections without a server world.";
            return false;
        }

        std::size_t MoveSteps{};
        if (World->GetPlayState() == Engine::EWorldPlayState::Playing) {
            mMoveAccumulator = std::clamp(mMoveAccumulator + DeltaTime, 0.0f, Game::PlayerMoveStep * Game::MaxPlayerMoveStepsPerFrame);
            MoveSteps = static_cast<std::size_t>(mMoveAccumulator / Game::PlayerMoveStep);
            mMoveAccumulator -= static_cast<float>(MoveSteps) * Game::PlayerMoveStep;
        }

        for (std::size_t Index{}; Listening && Index < Game::MaxNetworkPlayers; ++Index) {
            auto Connection{mDriver.Accept()};
            if (Connection == nullptr) {
                break;
            }
            if (mPeers.size() < Game::MaxNetworkPlayers - static_cast<std::size_t>(mHasLocalPlayer)) {
                FPeer& Peer{mPeers.emplace_back()};
                Peer.mConnection = std::move(Connection);
                Peer.mDeadline = std::chrono::steady_clock::now() + HandshakeTimeout;
            }
        }

        for (auto Position{mPeers.begin()}; Position != mPeers.end();) {
            if (PollPeer(*Position, *World)) {
                if (Position->mState == EState::Joined) {
                    ApplyPlayerMove(*Position, MoveSteps);
                }
                ++Position;
            } else {
                RemovePlayer(*Position);
                Position = mPeers.erase(Position);
            }
        }
        return true;
    }

    bool FServerSession::ReplicatePawns(Core::FString& Error) {
        if (mPeers.empty()) {
            return true;
        }

        using FClock = std::chrono::steady_clock;
        const auto Now{FClock::now()};
        if (mHasLocalPlayer) {
            if (Now < mNextPawnSnapshot) {
                return true;
            }
            constexpr auto Interval{std::chrono::duration_cast<FClock::duration>(Game::PawnSnapshotInterval)};
            const auto Next{mNextPawnSnapshot + Interval};
            mNextPawnSnapshot = Next > Now ? Next : Now + Interval;
        }
        const Uint64 ServerTimeMicroseconds{static_cast<Uint64>(std::chrono::duration_cast<std::chrono::microseconds>(Now - mPawnSnapshotOrigin).count())};

        Core::TArray<Game::FPawnState> Pawns{};
        Pawns.reserve(mPeers.size() + static_cast<std::size_t>(mHasLocalPlayer));
        if (mHasLocalPlayer) {
            const auto* World{mEngine.GetWorld(mWorldHandle)};
            const auto* Controller{World != nullptr ? World->GetFirstPlayerController() : nullptr};
            const auto* Pawn{Controller != nullptr && !Controller->IsPendingDestroy() ? Controller->GetPawn() : nullptr};
            if (Pawn != nullptr) {
                Pawns.push_back(CapturePawn(HostPlayerId, *Pawn));
            }
        }
        for (const auto& Peer : mPeers) {
            const auto* Controller{Peer.mController.Get()};
            const auto* Pawn{Controller != nullptr && !Controller->IsPendingDestroy() ? Controller->GetPawn() : nullptr};
            if (Peer.mState == EState::Joined && Pawn != nullptr) {
                Pawns.push_back(CapturePawn(Peer.mPlayerId, *Pawn));
            }
        }

        const auto HostId{mIsLobby ? GetRoomHost() : Uint64{}};
        Core::FString LobbyBlockReason{};
        const auto* World{mEngine.GetWorld(mWorldHandle)};
        if (mIsLobby && World != nullptr) {
            if (const auto* Instance{World->GetGameInstance()}) {
                Instance->TryGetSessionValue("Macaw.Lobby.BlockReason", LobbyBlockReason);
            }
        }
        const auto LobbyState{static_cast<Uint8>(mIsLobby && LobbyBlockReason.empty() && CanStartMatch() ? Game::LobbyCanStartFlag : 0)};
        for (auto Position{mPeers.begin()}; Position != mPeers.end();) {
            auto& Peer{*Position};
            if (Peer.mState == EState::Joined && !Peer.mConnection->HasPendingSend()) {
                const auto PeerLobbyState{static_cast<Uint8>(LobbyState | (Peer.mPlayerId == HostId ? Game::LobbyHostFlag : 0))};
                if (mIsLobby && Peer.mLastLobbyState != PeerLobbyState) {
                    const char Value{static_cast<char>(PeerLobbyState)};
                    if (!Peer.mConnection->Queue(Game::ENetMessage::LobbyState, std::string_view{&Value, 1})) {
                        RemovePlayer(Peer);
                        Position = mPeers.erase(Position);
                        continue;
                    }
                    Peer.mLastLobbyState = PeerLobbyState;
                }
                if (!ReplicatePeerPawns(Peer, Pawns, ServerTimeMicroseconds, Error)) {
                    return false;
                }
                if (mHasLuaNetworkGame && !ReplicateGame(Peer, *mEngine.GetWorld(mWorldHandle))) {
                    RemovePlayer(Peer);
                    Position = mPeers.erase(Position);
                    continue;
                }
            }
            if (Peer.mConnection->Flush()) {
                ++Position;
            } else {
                RemovePlayer(Peer);
                Position = mPeers.erase(Position);
            }
        }
        return true;
    }

    bool FServerSession::ReplicatePeerPawns(FPeer& Peer, std::span<const Game::FPawnState> Pawns, Uint64 ServerTimeMicroseconds, Core::FString& Error) {
        const auto* Controller{Peer.mController.Get()};
        if (Controller == nullptr || Controller->IsPendingDestroy()) {
            if (Reject(Peer, "The server player controller was removed.")) {
                return true;
            }
            Error = "Cannot queue the player controller removal notice.";
            return false;
        }

        Core::TArray<Game::FPawnBunch> Bunches{};
        for (const auto& Channel : Peer.mPawnChannels) {
            const auto Pawn{std::ranges::find(Pawns, Channel.mPlayerId, &Game::FPawnState::mPlayerId)};
            if (Pawn == Pawns.end() || Pawn->mPawnId != Channel.mPawnId) {
                Bunches.push_back({Channel.mId, Game::EPawnBunchType::Close, {}});
            }
        }

        Core::TArray<FPawnChannel> NextChannels{};
        NextChannels.reserve(Pawns.size());
        auto NextId{Peer.mNextPawnChannelId};
        for (const auto& Pawn : Pawns) {
            const auto Previous{std::ranges::find(Peer.mPawnChannels, Pawn.mPlayerId, &FPawnChannel::mPlayerId)};
            if (Previous == Peer.mPawnChannels.end() || Previous->mPawnId != Pawn.mPawnId) {
                if (NextId == 0) {
                    Error = "Pawn channel IDs are exhausted.";
                    return false;
                }
                const auto ChannelId{NextId++};
                Bunches.push_back({ChannelId, Game::EPawnBunchType::Open, Pawn});
                NextChannels.push_back({ChannelId, Pawn.mPlayerId, Pawn.mPawnId, Pawn.mMovement});
                continue;
            }

            auto& Channel{NextChannels.emplace_back(*Previous)};
            if (!PawnMovementMatches(Channel.mLastSentMovement, Pawn.mMovement)) {
                Game::FPawnBunch Bunch{Channel.mId, Game::EPawnBunchType::Update, {}};
                Bunch.mState.mMovement = Pawn.mMovement;
                Bunches.push_back(std::move(Bunch));
                Channel.mLastSentMovement = Pawn.mMovement;
            }
        }

        const auto* OwnedPawn{Controller->GetPawn()};
        const auto OwnedChannel{OwnedPawn != nullptr ? std::ranges::find(NextChannels, OwnedPawn->GetGuid(), &FPawnChannel::mPawnId) : NextChannels.end()};
        const Uint32 PawnChannelId{OwnedChannel != NextChannels.end() ? OwnedChannel->mId : 0};
        const bool PawnReferenceChanged{Peer.mReplicatedPawnChannelId != PawnChannelId};
        if (NextChannels.empty() && Bunches.empty() && !PawnReferenceChanged) {
            return true;
        }

        Core::FString ControllerPayload{};
        if (PawnReferenceChanged) {
            ControllerPayload = Game::EncodePlayerControllerState({Controller->GetGuid(), Controller->GetClass()->GetName(), PawnChannelId});
            if (ControllerPayload.empty()) {
                Error = "Cannot encode the owning player controller.";
                return false;
            }
        }

        const auto Payload{Game::EncodePawnBunches(ServerTimeMicroseconds, Bunches)};
        if (Payload.empty() || !Peer.mConnection->Queue(Game::ENetMessage::PawnBunches, Payload)) {
            Error = "Cannot queue pawn channel bunches.";
            return false;
        }
        if (PawnReferenceChanged && !Peer.mConnection->Queue(Game::ENetMessage::PlayerControllerState, ControllerPayload)) {
            Error = "Cannot queue the owning player controller's pawn reference.";
            return false;
        }

        if (const auto* Movement{Game::FindNetworkCharacterMovement(OwnedPawn)}; PawnChannelId != 0 && Movement != nullptr) {
            const Uint32 Acknowledgement{PawnReferenceChanged ? 0u : Peer.mAcknowledgedMove};
            const auto MoveState{Game::EncodeOwnerMoveState({PawnChannelId, Acknowledgement, Movement->GetMoveState()})};
            if (!Peer.mConnection->Queue(Game::ENetMessage::OwnerMoveState, MoveState)) {
                Error = "Cannot queue the authoritative player movement state.";
                return false;
            }
        }

        if (PawnReferenceChanged) {
            Peer.mPendingMoves.clear();
            Peer.mLastReceivedMove = 0;
            Peer.mAcknowledgedMove = 0;
            Peer.mMove = {};
            Peer.mLastMoveTime = {};
        }
        Peer.mPawnChannels = std::move(NextChannels);
        Peer.mNextPawnChannelId = NextId;
        Peer.mReplicatedPawnChannelId = PawnChannelId;
        return true;
    }

    bool FServerSession::RefreshMap(Core::FString& Error) {
        const Engine::FWorldContext* Context{mEngine.GetWorldContext(mWorldHandle)};
        if (Context == nullptr || Context->GetWorld() == nullptr) {
            Error = "Cannot describe the current server map.";
            return false;
        }

        mMapOffer = Game::DescribeNetMap(mProject, Context->GetTransitionState().mCurrentScenePath, Error);
        mGeneration = mEngine.GetWorldGeneration();
        mHasLuaNetworkGame = Context->GetWorld()->HasLuaNetworkGame();
        mIsLobby = !mLobbyScene.empty() && Context->GetTransitionState().mCurrentScenePath == mLobbyScene;
        mMoveAccumulator = {};
        return !mMapOffer.empty();
    }

    Uint64 FServerSession::GetRoomHost() const {
        Uint64 HostId{};
        for (const auto& Peer : mPeers) {
            if ((Peer.mState == EState::AwaitReady || Peer.mState == EState::Joined) && Peer.mPlayerId != 0 && (HostId == 0 || Peer.mPlayerId < HostId)) {
                HostId = Peer.mPlayerId;
            }
        }
        return HostId;
    }

    bool FServerSession::CanStartMatch() const {
        return !mMatchStarting && mPeers.size() >= 2 && std::ranges::all_of(mPeers, [](const FPeer& Peer) {
            return Peer.mState == EState::Joined;
        });
    }

    bool FServerSession::OfferLogin(FPeer& Peer, const Engine::UWorld& World, Core::FString& Error) {
        const Engine::AGameMode* Mode{World.GetAuthGameMode()};
        if (Mode == nullptr || !Mode->PreLogin(Error)) {
            if (Error.empty()) {
                Error = "The game mode is not accepting players.";
            }
            return false;
        }
        if (!Peer.mConnection->Queue(Game::ENetMessage::Welcome, mMapOffer)) {
            Error = "Cannot send the server map offer.";
            return false;
        }

        Peer.mState = EState::AwaitReady;
        Peer.mDeadline = std::chrono::steady_clock::now() + HandshakeTimeout;
        return true;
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
        if (Peer.mState == EState::Joined && Message.mType == Game::ENetMessage::SetNickname) {
            if (!Game::IsValidNickname(Message.mPayload)) return Reject(Peer, "Invalid nickname.");
            // A connection keeps its chosen name for the entire room, including map travel.
            if (!Peer.mNickname.empty()) return true;
            Peer.mNickname = Message.mPayload;
            auto* Controller{Peer.mController.Get()};
            auto* Pawn{Controller != nullptr ? Controller->GetPawn() : nullptr};
            if (mHasLuaNetworkGame && Pawn != nullptr) {
                World.CallLuaNetworkGame("Nickname", *Pawn, Peer.mPlayerId, Peer.mNickname, FVector{});
            }
            return true;
        }
        if (Message.mType == Game::ENetMessage::StartMatch) {
            if (Message.mPayload.empty() && Peer.mState == EState::Joined && mIsLobby && Peer.mPlayerId == GetRoomHost() && CanStartMatch()) {
                // Reserve roles in the authoritative lobby before travel; the same session values
                // are consumed by GameMode when every expected player has joined the match.
                auto* HostController{Peer.mController.Get()};
                auto* HostPawn{HostController != nullptr ? HostController->GetPawn() : nullptr};
                if (mHasLuaNetworkGame) {
                    const auto RoleResult{HostPawn != nullptr ? World.CallLuaNetworkGame("PrepareRoles", *HostPawn, Peer.mPlayerId, {}, FVector{}) : std::nullopt};
                    if (!RoleResult) {
                        return Peer.mConnection->Queue(Game::ENetMessage::RoomError, "플레이어의 역할을 배정할 수 없습니다.");
                    }
                    if (!RoleResult->empty()) {
                        return Peer.mConnection->Queue(Game::ENetMessage::RoomError, *RoleResult);
                    }
                }
                // Flush each player's private role before OpenScene can block.
                for (auto& Client : mPeers) {
                    Core::FString Role{};
                    if (auto* Instance{World.GetGameInstance()}) {
                        Instance->TryGetSessionValue("Macaw.MatchRole." + std::to_string(Client.mPlayerId), Role);
                    }
                    Client.mConnection->Queue(Game::ENetMessage::PrepareTravel, Role);
                    Client.mConnection->Flush();
                }
                // 로비 스크립트가 방장이 고른 맵을 "Macaw.MatchScene" 세션 값으로 남기면 그 맵으로 시작합니다.
                Core::FString ChosenScene{};
                const auto* Instance{World.GetGameInstance()};
                if (Instance != nullptr && Instance->TryGetSessionValue("Macaw.MatchScene", ChosenScene) && !ChosenScene.empty() && ChosenScene != mMatchScene) {
                    mMatchStarting = World.OpenScene(ChosenScene);
                    if (!mMatchStarting) {
                        MACAW_LOG(LogServerSession, Warning, "Cannot open the chosen match scene {}; using {}.", ChosenScene, mMatchScene);
                    }
                }
                if (!mMatchStarting) {
                    mMatchStarting = World.OpenScene(mMatchScene);
                }
                if (!mMatchStarting) {
                    for (auto& Client : mPeers) Client.mConnection->Queue(Game::ENetMessage::RoomError, "게임 맵을 열 수 없습니다.");
                    return true;
                }
            }
            if (!mMatchStarting) return Peer.mConnection->Queue(Game::ENetMessage::RoomError, "두 명 이상 입장한 뒤 방장이 시작할 수 있습니다.");
            return true;
        }
        if (Peer.mState == EState::AwaitReady && Peer.mPlayerId != 0 && Message.mType != Game::ENetMessage::Ready) {
            return true;
        }
        if (Peer.mState == EState::Joined && Message.mType == Game::ENetMessage::GameAction) {
            return mMatchStarting || HandleGameAction(Peer, World, Message.mPayload);
        }
        if (Peer.mState == EState::Joined && Message.mType == Game::ENetMessage::SendChat) {
            HandleChat(Peer, Message.mPayload);
            return true;
        }

        if (Peer.mState == EState::Joined && Message.mType == Game::ENetMessage::MoveInput) {
            Core::TArray<Game::FPlayerMove> Moves{};
            if (!Game::DecodePlayerMoves(Message.mPayload, Moves)) {
                return Reject(Peer, "Invalid player movement input.");
            }
            const auto* Pawn{GetPawnForMove(Peer, Moves.front().mPawnChannelId)};
            if (Pawn == nullptr) {
                return true;
            }
            if (Moves.front().mSequence - 1 != Peer.mLastReceivedMove) {
                return Reject(Peer, "Invalid player movement sequence.");
            }
            Peer.mLastReceivedMove = Moves.back().mSequence;
            const auto Now{std::chrono::steady_clock::now()};
            if (Game::FindNetworkCharacterMovement(Pawn) != nullptr) {
                if (Peer.mPendingMoves.size() + Moves.size() > Game::MaxPendingPlayerMoves) {
                    return Reject(Peer, "Too many queued player moves.");
                }
                for (const auto& Move : Moves) {
                    Peer.mPendingMoves.push_back({Move, Now});
                }
                return true;
            }

            const bool Jump{(Peer.mMove.mPawnChannelId == Moves.front().mPawnChannelId && Peer.mMove.mJump) || std::ranges::any_of(Moves, &Game::FPlayerMove::mJump)};
            Peer.mMove = Moves.back();
            Peer.mMove.mJump = Jump;
            Peer.mLastMoveTime = Now;
            return true;
        }
        if (Peer.mState == EState::AwaitHello && Message.mType == Game::ENetMessage::Hello) {
            if (Message.mPayload != Game::NetProtocolVersion) {
                return Reject(Peer, "Network protocol version mismatch.");
            }

            Core::FString Error{};
            return OfferLogin(Peer, World, Error) || Reject(Peer, Error);
        }
        if (Peer.mState != EState::AwaitReady || Message.mType != Game::ENetMessage::Ready) {
            return Reject(Peer, "Unexpected connection message.");
        }
        if (Message.mPayload != mMapOffer) {
            return Reject(Peer, "Client map does not match the server map.");
        }
        return CompleteLogin(Peer, World);
    }

    bool FServerSession::HandleGameAction(FPeer& Peer, Engine::UWorld& World, std::string_view Payload) {
        std::string_view Action{};
        FVector Direction{};
        if (!mHasLuaNetworkGame || !Game::DecodeGameAction(Payload, Action, Direction)) {
            return Reject(Peer, "Invalid game action.");
        }

        const auto Now{std::chrono::steady_clock::now()};
        if (Now >= Peer.mActionWindowEnd) {
            Peer.mActionWindowEnd = Now + GameActionWindow;
            Peer.mActionsInWindow = 0;
        }
        if (Peer.mActionsInWindow >= MaxGameActionsPerWindow) {
            return true;
        }

        ++Peer.mActionsInWindow;
        auto* Controller{Peer.mController.Get()};
        auto* Pawn{Controller != nullptr && !Controller->IsPendingDestroy() ? Controller->GetPawn() : nullptr};
        if (Pawn != nullptr && !Pawn->IsPendingDestroy() && Peer.mReplicatedPawnChannelId != 0 && !World.CallLuaNetworkGame("Action", *Pawn, Peer.mPlayerId, Action, Direction)) {
            MACAW_LOG(LogServerSession, Warning, "Cannot process game action '{}' for player {}.", Action, Peer.mPlayerId);
        }

        return true;
    }

    void FServerSession::HandleChat(FPeer& Peer, std::string_view Text) {
        if (mMatchStarting || Peer.mNickname.empty()) {
            return;
        }

        const auto Now{std::chrono::steady_clock::now()};
        if (Now >= Peer.mChatWindowEnd) {
            Peer.mChatWindowEnd = Now + ChatWindow;
            Peer.mChatMessagesInWindow = 0;
        }
        if (Peer.mChatMessagesInWindow >= MaxChatMessagesPerWindow) {
            return;
        }

        ++Peer.mChatMessagesInWindow;
        if (!Game::IsValidChatText(Text)) {
            return;
        }

        const Core::FString Payload{Game::EncodeChatMessage(Peer.mNickname, Text)};
        for (auto& Recipient : mPeers) {
            if (Recipient.mState == EState::Joined) {
                Recipient.mConnection->Queue(Game::ENetMessage::ChatMessage, Payload);
            }
        }
    }

    bool FServerSession::ReplicateGame(FPeer& Peer, Engine::UWorld& World) {
        const auto Now{std::chrono::steady_clock::now()};
        if (Now < Peer.mNextGameSnapshot) {
            return true;
        }

        auto* Controller{Peer.mController.Get()};
        auto* Pawn{Controller != nullptr ? Controller->GetPawn() : nullptr};
        if (Pawn == nullptr) {
            return true;
        }

        Peer.mNextGameSnapshot = Now + GameSnapshotInterval;
        const auto Snapshot{World.CallLuaNetworkGame("Snapshot", *Pawn, Peer.mPlayerId, {}, FVector{})};
        if (!Snapshot || Snapshot->empty()) {
            MACAW_LOG(LogServerSession, Warning, "Player {} game snapshot is empty (Lua Snapshot returned nothing).", Peer.mPlayerId);
        }
        return (Snapshot && !Snapshot->empty() && Peer.mConnection->Queue(Game::ENetMessage::GameSnapshot, *Snapshot)) || Reject(Peer, "Cannot send the game state.");
    }

    bool FServerSession::CompleteLogin(FPeer& Peer, Engine::UWorld& World) {
        Engine::AGameMode* Mode{World.GetAuthGameMode()};
        Engine::APlayerController* Controller{Mode != nullptr ? Mode->Login() : nullptr};
        if (Controller == nullptr) {
            return Reject(Peer, "The server could not create a player controller.");
        }

        Peer.mController = Controller;
        if (!Mode->PostLogin(Controller)) {
            RemovePlayer(Peer);
            return Reject(Peer, "The server could not start the player.");
        }

        Controller = Peer.mController.Get();
        Engine::APawn* Pawn{Controller != nullptr && !Controller->IsPendingDestroy() && Controller->GetWorld() == &World ? Controller->GetPawn() : nullptr};
        if (Pawn == nullptr) {
            RemovePlayer(Peer);
            return Reject(Peer, "The server could not spawn a player.");
        }

        const Uint64 PlayerId{Peer.mPlayerId == 0 ? mLastPlayerId + 1 : Peer.mPlayerId};
        Peer.mPlayerId = PlayerId;
        if (mHasLuaNetworkGame && !World.CallLuaNetworkGame("Join", *Pawn, PlayerId, {}, FVector{})) {
            RemovePlayer(Peer);
            return Reject(Peer, "Cannot register the player with the game rules.");
        }

        if (mHasLuaNetworkGame && !Peer.mNickname.empty()) {
            World.CallLuaNetworkGame("Nickname", *Pawn, PlayerId, Peer.mNickname, FVector{});
        }
        const auto Assignment{Game::EncodePlayerControllerState({Controller->GetGuid(), Controller->GetClass()->GetName(), 0})};
        if (Assignment.empty()) {
            RemovePlayer(Peer);
            return Reject(Peer, "The server could not describe the player controller.");
        }
        if (!Peer.mConnection->Queue(Game::ENetMessage::Joined, Assignment)) {
            return false;
        }
        mLastPlayerId = std::max(mLastPlayerId, PlayerId);
        Peer.mState = EState::Joined;
        MACAW_LOG(LogServerSession, Log, "Player {} joined with controller {} and pawn {}.", PlayerId, Controller->GetGuid().ToString(), Pawn->GetGuid().ToString());
        return true;
    }

    Engine::APawn* FServerSession::GetPawnForMove(const FPeer& Peer, Uint32 PawnChannelId) const {
        if (PawnChannelId != Peer.mReplicatedPawnChannelId) {
            return nullptr;
        }

        const auto* Controller{Peer.mController.Get()};
        auto* Pawn{Controller != nullptr && !Controller->IsPendingDestroy() ? Controller->GetPawn() : nullptr};
        const auto Channel{std::ranges::find(Peer.mPawnChannels, PawnChannelId, &FPawnChannel::mId)};
        return Pawn != nullptr && Channel != Peer.mPawnChannels.end() && Channel->mPlayerId == Peer.mPlayerId && Channel->mPawnId == Pawn->GetGuid() ? Pawn : nullptr;
    }

    void FServerSession::ExpirePlayerMoves(FPeer& Peer, std::size_t Steps) {
        const auto Now{std::chrono::steady_clock::now()};
        const std::size_t QueueLimit{Steps + Game::MaxPlayerMovesPerBatch};
        bool Jump{};
        while (!Peer.mPendingMoves.empty()) {
            const auto& Oldest{Peer.mPendingMoves.front()};
            const bool Expired{Now - Oldest.mReceivedAt >= MoveQueueLifetime};
            if (!Expired && Peer.mPendingMoves.size() <= QueueLimit) {
                break;
            }

            Jump |= !Expired && Oldest.mMove.mJump;
            Peer.mAcknowledgedMove = Oldest.mMove.mSequence;
            Peer.mPendingMoves.pop_front();
        }

        if (Jump && !Peer.mPendingMoves.empty()) {
            Peer.mPendingMoves.front().mMove.mJump = true;
        }
    }

    void FServerSession::ApplyPlayerMove(FPeer& Peer, std::size_t Steps) {
        const auto* Controller{Peer.mController.Get()};
        auto* ControlledPawn{Controller != nullptr && !Controller->IsPendingDestroy() ? Controller->GetPawn() : nullptr};
        const bool CanMove{!mHasLuaNetworkGame || (ControlledPawn != nullptr && ControlledPawn->GetWorld()->CallLuaNetworkGame("CanMove", *ControlledPawn, Peer.mPlayerId, {}, FVector{}).has_value())};
        auto* Movement{Game::FindNetworkCharacterMovement(ControlledPawn)};
        if (auto* Previous{Peer.mNetworkMovement.Get()}; Previous != Movement) {
            if (Previous != nullptr) {
                Previous->SetNetworkDriven(false);
            }
            Peer.mNetworkMovement = Movement;
            if (Movement != nullptr) {
                Movement->SetNetworkDriven(true);
            }
        }

        if (Movement != nullptr) {
            Engine::UWorld::FDispatchScope Scope{ControlledPawn->GetWorld()};
            const auto Now{std::chrono::steady_clock::now()};
            if (!Peer.mPendingMoves.empty() && GetPawnForMove(Peer, Peer.mPendingMoves.front().mMove.mPawnChannelId) == ControlledPawn) {
                ExpirePlayerMoves(Peer, Steps);
            }
            for (std::size_t Index{}; Index < Steps && !ControlledPawn->IsPendingDestroy(); ++Index) {
                if (Peer.mPendingMoves.empty() || GetPawnForMove(Peer, Peer.mPendingMoves.front().mMove.mPawnChannelId) != ControlledPawn) {
                    const bool HoldInput{Now - Peer.mLastMoveTime < CharacterMoveHold && GetPawnForMove(Peer, Peer.mMove.mPawnChannelId) == ControlledPawn};
                    Movement->SetSprinting(CanMove && HoldInput && Peer.mMove.mSprint);
                    Movement->SimulateNetworkMove(Game::PlayerMoveStep, CanMove && HoldInput ? Peer.mMove.mDirection : FVector{});
                    continue;
                }
                const auto Queued{Peer.mPendingMoves.front()};
                Peer.mPendingMoves.pop_front();
                const auto& Move{Queued.mMove};
                Peer.mMove = Move;
                Peer.mMove.mJump = false;
                Peer.mLastMoveTime = Queued.mReceivedAt;
                Movement->SetSprinting(CanMove && Move.mSprint);
                if (CanMove && Move.mJump) {
                    CoreUObject::Cast<Engine::ACharacter>(ControlledPawn)->Jump();
                }
                Movement->SimulateNetworkMove(Game::PlayerMoveStep, CanMove ? Move.mDirection : FVector{});
                Peer.mAcknowledgedMove = Move.mSequence;
            }
            return;
        }

        auto* Pawn{GetPawnForMove(Peer, Peer.mMove.mPawnChannelId)};
        if (!CanMove || Pawn == nullptr || std::chrono::steady_clock::now() - Peer.mLastMoveTime >= MoveTimeout) {
            Peer.mMove = {};
            return;
        }

        const bool Jump{std::exchange(Peer.mMove.mJump, false)};
        Pawn->AddMovementInput(Peer.mMove.mDirection);
        if (auto* Character{CoreUObject::Cast<Engine::ACharacter>(Pawn)}; Jump && Character != nullptr) {
            Character->Jump();
        }
    }

    bool FServerSession::Reject(FPeer& Peer, std::string_view Reason) {
        MACAW_LOG(LogServerSession, Warning, "Rejecting player {}: {}", Peer.mPlayerId, Reason);
        Peer.mState = EState::Closing;
        Peer.mDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
        return Peer.mConnection->Queue(Game::ENetMessage::Rejected, Reason);
    }

    void FServerSession::RemovePlayer(FPeer& Peer) {
        if (auto* Movement{Peer.mNetworkMovement.Get()}) {
            Movement->SetNetworkDriven(false);
        }
        Engine::APlayerController* Controller{Peer.mController.Get()};
        if (Controller != nullptr) {
            Engine::UWorld* World{Controller->GetWorld()};
            if (World != nullptr) {
                if (auto* Pawn{Controller->GetPawn()}; mHasLuaNetworkGame && Pawn != nullptr && Peer.mPlayerId != 0) {
                    World->CallLuaNetworkGame("Leave", *Pawn, Peer.mPlayerId, {}, FVector{});
                }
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
