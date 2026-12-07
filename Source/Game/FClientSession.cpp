#include "FClientSession.h"
#include "GameRuntime.h"
#include "Core/Input.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/FReflectionRegistry.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "CoreUObject/Reflection/UClass.h"
#include "Engine/ACharacter.h"
#include "Engine/APawn.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/APlayerController.h"
#include "Engine/Audio/FAudioSystem.h"
#include "Engine/Component/UParticleSystemComponent.h"
#include "Engine/ULevel.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/Component/UMeshComponent.h"
#include "Engine/Component/USkeletalMeshComponent.h"
#include "Engine/Component/UStaticMeshComponent.h"
#include "Engine/UWorld.h"
#include "Engine/UWorldSettings.h"
#include "Network/NetTransport.h"

#include <algorithm>
#include <array>
#include <limits>

namespace Game {

    namespace {
        constexpr std::chrono::milliseconds MoveInterval{33};
        constexpr std::chrono::milliseconds MoveBatchWait{17};
        constexpr float OwnerSmoothingTime{0.1f};
        constexpr float OwnerCorrectionSnapDistanceSquared{1.0f};
        constexpr float RemoteLocationSmoothingTime{0.1f};
        constexpr float RemoteRotationSmoothingTime{0.05f};
        constexpr float MaxRemoteExtrapolationTime{0.1f};
        constexpr float MaxRemoteSmoothingDistance{2.56f};
        constexpr float RemoteCorrectionSnapDistanceSquared{3.84f * 3.84f};

        bool MoveStatesMatch(const Engine::FCharacterMoveState& A, const Engine::FCharacterMoveState& B) {
            return A.mMovementMode == B.mMovementMode && A.mTransform.Equals(B.mTransform, 0.002f) && A.mVelocity.Equals(B.mVelocity, 0.002f) && A.mFloorNormal.Equals(B.mFloorNormal, 0.002f);
        }

        void SetMeshRenderTransformOffset(Engine::APawn& Pawn, const FTransform& Offset) {
            for (const auto& Component : Pawn.GetComponents()) {
                if (auto* Mesh{CoreUObject::Cast<Engine::UMeshComponent>(Component.get())}) {
                    Mesh->SetRenderTransformOffset(Offset);
                }
            }
        }

        bool AddPawnMeshIfNeeded(Engine::APawn& Pawn) {
            for (const auto& Component : Pawn.GetComponents()) {
                const auto* Skeletal{CoreUObject::Cast<Engine::USkeletalMeshComponent>(Component.get())};
                if (CoreUObject::Cast<Engine::UStaticMeshComponent>(Component.get()) != nullptr || (Skeletal != nullptr && (Skeletal->GetSkeletalMesh() != nullptr || !Skeletal->GetMeshPath().empty()))) {
                    return true;
                }
            }

            auto Mesh{CoreUObject::NewObject<Engine::UStaticMeshComponent>()};
            Mesh->SetName("NetworkPawnMesh");
            Mesh->SetCollisionEnabled(false);
            Mesh->SetGenerateOverlapEvents(false);
            auto* MeshComponent{Mesh.get()};
            auto* Root{Pawn.GetRootComponent()};
            if (Root != nullptr) {
                Mesh->SetTransform(FTransform{FVector{}, FQuat{}, FVector{0.6f, 0.6f, 1.8f}});
            }
            return Pawn.AddComponent(std::move(Mesh)) && (Root == nullptr || MeshComponent->SetAttachParent(Root));
        }

        Engine::APawn* SpawnReplica(Engine::UWorld& World, const Game::FPawnState& State) {
            const auto* Class{CoreUObject::FReflectionRegistry::FindClass(State.mClassName)};
            if (Class == nullptr || !Class->IsChildOf(Engine::APawn::StaticClass())) {
                return nullptr;
            }

            auto* Pawn{CoreUObject::Cast<Engine::APawn>(World.SpawnActor(Class))};
            if (Pawn == nullptr) {
                return nullptr;
            }

            auto* Character{CoreUObject::Cast<Engine::ACharacter>(Pawn)};
            if (!Pawn->SetActorTransform(State.mMovement.mTransform) || (Character != nullptr && !Character->ApplyPlayerDefaults()) || !AddPawnMeshIfNeeded(*Pawn)) {
                World.DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Pawn));
                return nullptr;
            }
            if (auto* Movement{Game::FindNetworkCharacterMovement(Pawn)}) {
                Movement->SetNetworkDriven(true);
            }
            if (auto* Mesh{Character != nullptr ? Character->GetMesh() : nullptr}) {
                Mesh->SetApplyRootMotionToActor(false);
            }
            return Pawn;
        }
    }

    bool FClientSession::Start(Engine::UWorld& World, const Game::FPlayerControllerState& State) {
        if (World.GetNetMode() != Engine::ENetMode::Client || World.GetFirstPlayerController() != nullptr || !State.mControllerId.IsValid() || State.mPawnChannelId != 0) {
            return false;
        }

        const auto* Class{CoreUObject::FReflectionRegistry::FindClass(State.mClassName)};
        if (Class == nullptr || !Class->IsChildOf(Engine::APlayerController::StaticClass())) {
            return false;
        }

        auto* Controller{CoreUObject::Cast<Engine::APlayerController>(World.SpawnActor(Class))};
        if (Controller == nullptr) {
            return false;
        }
        if (!World.SetClientPlayerController(Controller) || !Controller->InitializeOwningClient()) {
            if (World.GetFirstPlayerController() == Controller) {
                World.SetClientPlayerController(nullptr);
            }
            World.DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Controller));
            return false;
        }

        mPawnChannels.clear();
        mGameSnapshot.clear();
        mRoomNotice.clear();
        mLobbyState.reset();
        mTravelPending = false;
        mGamePresentationStarted = false;
        mLocalPlayerController = Controller;
        mServerControllerId = State.mControllerId;
        mOwnedPawnChannelId = 0;
        mLastPawnChannelId = 0;
        ResetPrediction();
        mLastPawnBunchTime.reset();
        mHasPredictionPhysics = World.CreatePhysicsScene();
        return true;
    }

    std::optional<Uint8> FClientSession::GetLobbyState() const {
        return mLobbyState;
    }

    const Core::FString& FClientSession::GetRoomNotice() const {
        return mRoomNotice;
    }

    const std::deque<FClientSession::FReceivedChat>& FClientSession::GetChatHistory() const {
        return mChatHistory;
    }

    void FClientSession::ClearChatHistory() {
        mChatHistory.clear();
    }

    bool FClientSession::Tick(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime, Core::FString& TravelOffer, Core::FString& Error) {
        if (!Connection.Poll()) {
            Error = "Disconnected from the server.";
            return false;
        }

        Game::FNetMessage Message{};
        Core::TArray<Game::FPawnBunch> Bunches{};
        std::optional<Game::FOwnerMoveState> OwnerMove{};
        while (Connection.Read(Message)) {
            if (Message.mType == Game::ENetMessage::PrepareTravel) {
                mLoadingRole = (Message.mPayload == "Hider" || Message.mPayload == "Hunter") ? Message.mPayload : Core::FString{};
                mTravelPending = true;
                continue;
            }
            if (Message.mType == Game::ENetMessage::Travel && !Message.mPayload.empty()) {
                TravelOffer = std::move(Message.mPayload);
                return true;
            }
            if (Message.mType == Game::ENetMessage::LobbyState && Message.mPayload.size() == 1) {
                mLobbyState = static_cast<Uint8>(Message.mPayload.front());
                mRoomNotice.clear();
                continue;
            }
            if (Message.mType == Game::ENetMessage::RoomError) {
                mRoomNotice = std::move(Message.mPayload);
                mTravelPending = false;
                continue;
            }
            if (Message.mType == Game::ENetMessage::GameSnapshot) {
                mGameSnapshot = std::move(Message.mPayload);
                continue;
            }
            if (Message.mType == Game::ENetMessage::ChatMessage) {
                constexpr std::size_t MaxChatHistory{50};
                Game::FChatMessage Chat{};
                if (Game::DecodeChatMessage(Message.mPayload, Chat)) {
                    if (mChatHistory.size() == MaxChatHistory) {
                        mChatHistory.pop_front();
                    }
                    mChatHistory.push_back({std::move(Chat), std::chrono::steady_clock::now()});
                }
                continue;
            }
            if (Message.mType == Game::ENetMessage::PlayerControllerState) {
                Game::FPlayerControllerState State{};
                if (!Game::DecodePlayerControllerState(Message.mPayload, State) || !ApplyPlayerControllerState(State)) {
                    Error = "The server sent an invalid player controller state.";
                    return false;
                }
                continue;
            }
            if (Message.mType == Game::ENetMessage::OwnerMoveState) {
                Game::FOwnerMoveState State{};
                if (!Game::DecodeOwnerMoveState(Message.mPayload, State)) {
                    Error = "The server sent an invalid player movement state.";
                    return false;
                }
                if (State.mPawnChannelId == mOwnedPawnChannelId) {
                    OwnerMove = State;
                }
                continue;
            }
            Uint64 ServerTimeMicroseconds{};
            if (Message.mType != Game::ENetMessage::PawnBunches || !Game::DecodePawnBunches(Message.mPayload, ServerTimeMicroseconds, Bunches) || (mLastPawnBunchTime && ServerTimeMicroseconds <= *mLastPawnBunchTime)) {
                Error = Message.mType == Game::ENetMessage::Rejected ? Message.mPayload : "The server sent invalid pawn channel bunches.";
                return false;
            }
            for (const auto& Bunch : Bunches) {
                if (!ApplyPawnBunch(World, Bunch)) {
                    Error = "Cannot apply a pawn channel bunch.";
                    return false;
                }
            }
            mLastPawnBunchTime = ServerTimeMicroseconds;
        }

        if (mTravelPending) return Connection.Flush();
        UpdateTransforms(DeltaTime);
        if (OwnerMove && OwnerMove->mPawnChannelId == mOwnedPawnChannelId && !ReconcileOwnerMove(*OwnerMove)) {
            Error = "Cannot reconcile the authoritative player movement state.";
            return false;
        }
        if (!World.Input(Input, DeltaTime)) {
            Error = "Cannot route input to the local player controller.";
            return false;
        }
        if (!SendPlayerMove(Connection, DeltaTime)) {
            Error = "Cannot queue player movement input.";
            return false;
        }
        if (!mGameSnapshot.empty() && !TickGamePresentation(World, Connection, Input, DeltaTime)) {
            Error = "Cannot update the network game presentation.";
            return false;
        }

        TickPresentation(World, DeltaTime);
        return true;
    }

    bool FClientSession::ApplyPawnBunch(Engine::UWorld& World, const Game::FPawnBunch& Bunch) {
        if (Bunch.mType == Game::EPawnBunchType::Open) {
            return OpenPawnChannel(World, Bunch);
        }

        const auto Channel{mPawnChannels.find(Bunch.mChannelId)};
        if (Channel == mPawnChannels.end()) {
            return false;
        }

        if (Bunch.mType == Game::EPawnBunchType::Close) {
            if (mOwnedPawnChannelId == Bunch.mChannelId) {
                auto* Controller{mLocalPlayerController.Get()};
                if (Controller == nullptr || !Controller->ApplyReplicatedPawn(nullptr)) {
                    return false;
                }
                mOwnedPawnChannelId = 0;
                ResetPrediction();
            }
            if (auto* Pawn{Channel->second.mPawn.Get()}) {
                World.DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Pawn));
            }
            mPawnChannels.erase(Channel);
        } else {
            Channel->second.mServerMovement = Bunch.mState.mMovement;
            Channel->second.mHasMovementUpdate = true;
        }
        return true;
    }

    bool FClientSession::OpenPawnChannel(Engine::UWorld& World, const Game::FPawnBunch& Bunch) {
        const auto& State{Bunch.mState};
        if (Bunch.mChannelId <= mLastPawnChannelId || mPawnChannels.size() >= Game::MaxNetworkPlayers || std::ranges::any_of(mPawnChannels, [&State](const auto& Entry) { return Entry.second.mPlayerId == State.mPlayerId || Entry.second.mPawnId == State.mPawnId; })) {
            return false;
        }

        auto* Pawn{SpawnReplica(World, State)};
        if (Pawn == nullptr) {
            return false;
        }

        mPawnChannels.emplace(Bunch.mChannelId, FPawnChannel{CoreUObject::MakeObjectRef<Engine::APawn>(Pawn), State.mPlayerId, State.mPawnId, State.mMovement});
        mLastPawnChannelId = Bunch.mChannelId;
        return true;
    }

    bool FClientSession::ApplyPlayerControllerState(const Game::FPlayerControllerState& State) {
        auto* Controller{mLocalPlayerController.Get()};
        if (Controller == nullptr || State.mControllerId != mServerControllerId || State.mClassName != Controller->GetClass()->GetName()) {
            return false;
        }
        if (State.mPawnChannelId == mOwnedPawnChannelId) {
            return true;
        }

        const auto Channel{mPawnChannels.find(State.mPawnChannelId)};
        auto* Pawn{Channel != mPawnChannels.end() ? Channel->second.mPawn.Get() : nullptr};
        if ((State.mPawnChannelId != 0 && Pawn == nullptr) || !Controller->ApplyReplicatedPawn(Pawn)) {
            return false;
        }

        if (const auto PreviousChannel{mPawnChannels.find(mOwnedPawnChannelId)}; PreviousChannel != mPawnChannels.end()) {
            PreviousChannel->second.mMeshTranslationOffset = mOwnerPresentationOffset;
            PreviousChannel->second.mHasMovementUpdate = true;
        }
        if (Pawn != nullptr) {
            Channel->second.mMeshTranslationOffset = {};
            Channel->second.mMeshRotationOffset = {};
            SetMeshRenderTransformOffset(*Pawn, FTransform{});
        }

        mOwnedPawnChannelId = State.mPawnChannelId;
        ResetPrediction();
        return true;
    }

    bool FClientSession::ReconcileOwnerMove(const Game::FOwnerMoveState& State) {
        const auto* Controller{mLocalPlayerController.Get()};
        const auto* Pawn{Controller != nullptr ? Controller->GetPawn() : nullptr};
        auto* Movement{Game::FindNetworkCharacterMovement(Pawn)};
        const Uint32 Acknowledged{State.mAcknowledgedMove};
        if (Movement == nullptr || Acknowledged > mLastSentMove || (mLastOwnerMoveState && Acknowledged < mLastOwnerMoveState->mAcknowledgedMove)) {
            return false;
        }

        std::optional<Engine::FCharacterMoveState> Predicted{};
        while (!mPendingMoves.empty() && mPendingMoves.front().mMove.mSequence <= Acknowledged) {
            Predicted = mPendingMoves.front().mPredictedState;
            mPendingMoves.pop_front();
        }

        const bool Unchanged{mLastOwnerMoveState && Acknowledged == mLastOwnerMoveState->mAcknowledgedMove && MoveStatesMatch(mLastOwnerMoveState->mState, State.mState)};
        mLastOwnerMoveState = State;
        if (Unchanged || (Predicted && MoveStatesMatch(*Predicted, State.mState))) {
            return true;
        }
        const FVector PreviousLocation{Pawn->GetActorLocation()};
        if (!Movement->ApplyMoveState(State.mState)) {
            return false;
        }

        for (auto& Pending : mPendingMoves) {
            PredictMove(Pending, *Movement);
        }

        const FVector Correction{PreviousLocation - Pawn->GetActorLocation()};
        const FVector PresentationOffset{mOwnerPresentationOffset + Correction};
        mOwnerPresentationOffset = Correction.LengthSquared() < OwnerCorrectionSnapDistanceSquared && PresentationOffset.LengthSquared() < OwnerCorrectionSnapDistanceSquared ? PresentationOffset : FVector{};
        return true;
    }

    void FClientSession::ResetPrediction() {
        mPendingMoves.clear();
        mUnsentMoves.clear();
        mLastOwnerMoveState.reset();
        mLastRecordedMove = 0;
        mLastSentMove = 0;
        mLastMoveDirection = {};
        mOwnerPresentationOffset = {};
        mLastMoveSprint = false;
        mMoveAccumulator = {};
        mNextMoveTime = {};
        mMoveBatchDeadline = {};
    }

    void FClientSession::PredictMove(FPendingMove& Move, Engine::UCharacterMovementComponent& Movement) {
        Move.mPredictedState.reset();
        if (!mHasPredictionPhysics) {
            return;
        }

        Movement.SetSprinting(Move.mMove.mSprint);
        if (Move.mMove.mJump) {
            Movement.DoJump();
        }
        Movement.SimulateNetworkMove(Game::PlayerMoveStep, Move.mMove.mDirection);
        Move.mPredictedState = Movement.GetMoveState();
    }

    void FClientSession::UpdateTransforms(float DeltaTime) {
        const float OwnedAlpha{std::clamp(DeltaTime * 25.0f, 0.0f, 1.0f)};
        for (auto& [ChannelId, Channel] : mPawnChannels) {
            auto* Pawn{Channel.mPawn.Get()};
            if (Pawn == nullptr) {
                continue;
            }
            if (ChannelId != mOwnedPawnChannelId) {
                UpdateRemoteTransform(*Pawn, Channel, DeltaTime);
            } else if (!mLastOwnerMoveState) {
                const auto& Target{Channel.mServerMovement.mTransform};
                const FTransform Current{Pawn->GetActorTransform()};
                Pawn->SetActorTransform({Current.mLocation.Lerp(Target.mLocation, OwnedAlpha), Current.mRotation.Nlerp(Target.mRotation, OwnedAlpha), Target.mScale});
            }
        }
    }

    void FClientSession::UpdateRemoteTransform(Engine::APawn& Pawn, FPawnChannel& Channel, float DeltaTime) {
        const auto& State{Channel.mServerMovement};
        auto* Movement{Game::FindNetworkCharacterMovement(&Pawn)};
        if (Channel.mHasMovementUpdate) {
            const FTransform Previous{Pawn.GetActorTransform()};
            if (!Previous.Equals(State.mTransform) && Pawn.SetActorTransform(State.mTransform)) {
                const FVector Correction{Previous.mLocation - State.mTransform.mLocation};
                if (Correction.LengthSquared() > RemoteCorrectionSnapDistanceSquared) {
                    Channel.mMeshTranslationOffset = {};
                    Channel.mMeshRotationOffset = {};
                } else {
                    Channel.mMeshTranslationOffset = (Channel.mMeshTranslationOffset + Correction).ClampedLength(MaxRemoteSmoothingDistance);
                    Channel.mMeshRotationOffset = (Channel.mMeshRotationOffset * Previous.mRotation * State.mTransform.mRotation.Inverse()).Normalized();
                }
            }
            if (Movement != nullptr) {
                Movement->ApplyReplicatedMovement(State.mVelocity, State.mMode);
                Channel.mRemainingExtrapolationTime = MaxRemoteExtrapolationTime;
            }
            Channel.mHasMovementUpdate = false;
        }

        const float MoveTime{std::clamp(DeltaTime, 0.0f, Channel.mRemainingExtrapolationTime)};
        Channel.mRemainingExtrapolationTime -= MoveTime;
        if (Movement != nullptr && MoveTime > 0.0f && !State.mVelocity.IsNearlyZero()) {
            const auto* World{Pawn.GetWorld()};
            const auto* Settings{World != nullptr ? World->GetWorldSettings() : nullptr};
            const float StepTime{Settings != nullptr ? MoveTime * Settings->GetTimeDilation() : MoveTime};
            Movement->MoveUpdatedComponent(State.mVelocity * StepTime, Pawn.GetActorTransform().mRotation, true);
        }

        const float LocationTime{State.mVelocity.IsNearlyZero() ? RemoteLocationSmoothingTime * 0.5f : RemoteLocationSmoothingTime};
        Channel.mMeshTranslationOffset = Channel.mMeshTranslationOffset.Lerp(FVector{}, std::clamp(DeltaTime / LocationTime, 0.0f, 1.0f));
        Channel.mMeshRotationOffset = Channel.mMeshRotationOffset.Nlerp(FQuat{}, std::clamp(DeltaTime / RemoteRotationSmoothingTime, 0.0f, 1.0f));
        if (Channel.mMeshTranslationOffset.IsNearlyZero() && Channel.mMeshRotationOffset.Equals(FQuat{})) {
            Channel.mMeshTranslationOffset = {};
            Channel.mMeshRotationOffset = {};
            SetMeshRenderTransformOffset(Pawn, FTransform{});
            return;
        }

        const auto& RotationOffset{Channel.mMeshRotationOffset};
        const FVector Location{Pawn.GetActorLocation()};
        const FVector TranslationOffset{Channel.mMeshTranslationOffset + (Location - RotationOffset.RotateVector(Location))};
        SetMeshRenderTransformOffset(Pawn, {TranslationOffset, RotationOffset, FVector{1.0f, 1.0f, 1.0f}});
    }

    void FClientSession::TickPresentation(Engine::UWorld& World, float DeltaTime) {
        Engine::UWorld::FDispatchScope Scope{&World};
        const float Alpha{std::clamp(DeltaTime / OwnerSmoothingTime, 0.0f, 1.0f)};
        mOwnerPresentationOffset = mOwnerPresentationOffset.Lerp(FVector{}, Alpha);

        for (const auto& [ChannelId, Channel] : mPawnChannels) {
            auto* Pawn{Channel.mPawn.Get()};
            if (Pawn == nullptr || Pawn->IsPendingDestroy()) {
                continue;
            }

            for (const auto& Component : Pawn->GetComponents()) {
                if (auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(Component.get())}) {
                    Mesh->TickAnimation(DeltaTime);
                }
            }

            if (ChannelId != mOwnedPawnChannelId) {
                continue;
            }

            SetMeshRenderTransformOffset(*Pawn, {mOwnerPresentationOffset, FQuat{}, FVector{1.0f, 1.0f, 1.0f}});
            auto* Character{CoreUObject::Cast<Engine::ACharacter>(Pawn)};
            auto* Boom{Character != nullptr && Character->GetFollowCamera() == World.GetActiveCamera() ? Character->GetCameraBoom() : nullptr};
            if (Boom != nullptr) {
                Boom->UpdateDesiredArmLocation(DeltaTime, mOwnerPresentationOffset);
            } else if (auto* Controller{mLocalPlayerController.Get()}) {
                Controller->UpdateOwningClientCamera(mOwnerPresentationOffset);
            }
        }

        if (auto* CameraManager{World.GetPlayerCameraManager()}) {
            CameraManager->UpdateCamera(Core::FTime::FromBase(DeltaTime));
        }

        // 클라이언트 월드는 BeginPlay하지 않아 액터 틱이 돌지 않습니다.
        // 그래서 파티클(사격 이펙트, 맵의 불 등)은 직접 흘리고, 소리는 리스너 위치와 끝난 소리 정리를 직접 맡깁니다.
        for (Engine::ULevel* Level : World.GetActiveLevels()) {
            if (Level == nullptr) {
                continue;
            }
            for (const auto& Actor : Level->GetActors()) {
                if (Actor == nullptr || Actor->IsPendingDestroy()) {
                    continue;
                }
                for (const auto& Component : Actor->GetComponents()) {
                    if (auto* Particles{CoreUObject::Cast<Engine::UParticleSystemComponent>(Component.get())}) {
                        Particles->Tick(DeltaTime);
                    }
                }
            }
        }
        Engine::FAudioSystem::Get().Tick(World);
    }

    bool FClientSession::TickGamePresentation(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime) {
        if (!mGamePresentationStarted) {
            // PlayerController.lua가 마지막이어야 합니다(마지막 스크립트의 Tick만 스냅숏과 함께 불림). Lobby.lua는 로비 맵에서만 설정창을 엽니다.
            constexpr std::array<std::string_view, 3> Scripts{"Scripts/GameMode.lua", "Scripts/Lobby.lua", "Scripts/PlayerController.lua"};
            if (!World.StartLuaNetworkClient(Scripts)) {
                return false;
            }

            mGamePresentationStarted = true;
        }

        Core::TArray<std::pair<Uint64, Engine::AActor*>> Pawns{};
        Pawns.reserve(mPawnChannels.size());
        for (const auto& [ChannelId, Channel] : mPawnChannels) {
            if (auto* Pawn{Channel.mPawn.Get()}; Pawn != nullptr && !Pawn->IsPendingDestroy()) {
                Pawns.emplace_back(Channel.mPlayerId, Pawn);
            }
        }

        Core::TArray<Core::FString> Actions{};
        if (!World.TickLuaNetworkClient(Input, DeltaTime, mGameSnapshot, Pawns, Actions)) {
            return false;
        }

        const auto* Controller{mLocalPlayerController.Get()};
        if (Controller == nullptr || mOwnedPawnChannelId == 0 || !Input.IsGameInputEnabled()) {
            return true;
        }

        const FVector Direction{FQuat{Controller->GetControlRotation()}.RotateVector(FVector{1.0f, 0.0f, 0.0f})};
        for (const auto& Action : Actions) {
            if (!Connection.Queue(Game::ENetMessage::GameAction, Game::EncodeGameAction(Action, Direction))) {
                return false;
            }
        }

        return Connection.Flush();
    }

    bool FClientSession::SendPlayerMove(Game::FNetConnection& Connection, float DeltaTime) {
        auto* Controller{mLocalPlayerController.Get()};
        if (Controller == nullptr || Controller->GetPawn() == nullptr || mOwnedPawnChannelId == 0) {
            return true;
        }

        const auto Now{std::chrono::steady_clock::now()};
        auto* Movement{Game::FindNetworkCharacterMovement(Controller->GetPawn())};
        if (Movement == nullptr) {
            if (Now < mNextMoveTime || Connection.HasPendingSend()) {
                return true;
            }
            mNextMoveTime = Now + MoveInterval;
            Game::FPlayerMove Move{};
            return RecordPlayerMove(*Controller, Move) && FlushPlayerMoves(Connection);
        }
        if (!mLastOwnerMoveState) {
            return true;
        }

        mMoveAccumulator = std::min(mMoveAccumulator + DeltaTime, Game::PlayerMoveStep * Game::MaxPlayerMoveStepsPerFrame);
        const bool ChangedMovement{!mLastMoveDirection.Equals(Controller->GetClientMoveDirection()) || mLastMoveSprint != Controller->IsClientSprinting()};
        const bool StepImmediately{ChangedMovement && mMoveAccumulator > 0.0f};
        bool FlushImmediately{};
        for (std::size_t Index{}; Index < Game::MaxPlayerMoveStepsPerFrame && mPendingMoves.size() < Game::MaxPendingPlayerMoves; ++Index) {
            if (mMoveAccumulator < Game::PlayerMoveStep && (Index != 0 || !StepImmediately)) {
                break;
            }
            Game::FPlayerMove Move{};
            if (mUnsentMoves.empty()) {
                mMoveBatchDeadline = Now + MoveBatchWait;
            }
            if (!RecordPlayerMove(*Controller, Move)) {
                return false;
            }
            FlushImmediately |= Move.mSequence == 1 || Move.mJump || !mLastMoveDirection.Equals(Move.mDirection) || mLastMoveSprint != Move.mSprint;
            mLastMoveDirection = Move.mDirection;
            mLastMoveSprint = Move.mSprint;
            mMoveAccumulator -= Game::PlayerMoveStep;
            auto& Pending{mPendingMoves.emplace_back(FPendingMove{Move})};
            PredictMove(Pending, *Movement);
        }

        const bool BatchReady{!mUnsentMoves.empty() && (FlushImmediately || mUnsentMoves.size() >= 2 || Now >= mMoveBatchDeadline)};
        return !BatchReady || FlushPlayerMoves(Connection);
    }

    bool FClientSession::RecordPlayerMove(Engine::APlayerController& Controller, Game::FPlayerMove& Move) {
        if (mLastRecordedMove == std::numeric_limits<Uint32>::max() || mUnsentMoves.size() >= Game::MaxPlayerMovesPerBatch) {
            return false;
        }

        Move = {mOwnedPawnChannelId, ++mLastRecordedMove, Controller.GetClientMoveDirection().ClampedLength(1.0f), Controller.ConsumeClientJumpInput(), Controller.IsClientSprinting()};
        mUnsentMoves.push_back(Move);
        return true;
    }

    bool FClientSession::FlushPlayerMoves(Game::FNetConnection& Connection) {
        const auto Payload{Game::EncodePlayerMoves(mUnsentMoves)};
        if (Payload.empty() || !Connection.Queue(Game::ENetMessage::MoveInput, Payload)) {
            return false;
        }
        mLastSentMove = mUnsentMoves.back().mSequence;
        mUnsentMoves.clear();
        return Connection.Flush();
    }

}
