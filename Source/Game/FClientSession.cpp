#include "FClientSession.h"
#include "GameRuntime.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/FReflectionRegistry.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "CoreUObject/Reflection/UClass.h"
#include "Engine/ACharacter.h"
#include "Engine/APawn.h"
#include "Engine/APlayerController.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/Component/UMeshComponent.h"
#include "Engine/Component/USkeletalMeshComponent.h"
#include "Engine/Component/UStaticMeshComponent.h"
#include "Engine/UWorld.h"
#include "Network/NetTransport.h"

#include <algorithm>
#include <limits>

namespace Game {

    namespace {
        constexpr std::chrono::milliseconds MoveInterval{33};
        constexpr std::chrono::milliseconds MoveBatchWait{17};
        constexpr float MeshSmoothingTime{0.1f};
        constexpr float OwnerCorrectionSnapDistanceSquared{1.0f};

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
        mLocalPlayerController = Controller;
        mServerControllerId = State.mControllerId;
        mOwnedPawnChannelId = 0;
        mLastPawnChannelId = 0;
        ResetPrediction();
        mLastSnapshotTime.reset();
        mHasPredictionPhysics = World.CreatePhysicsScene();
        return true;
    }

    bool FClientSession::Tick(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime, Core::FString& Error) {
        if (!Connection.Poll()) {
            Error = "Disconnected from the server.";
            return false;
        }

        Game::FNetMessage Message{};
        Core::TArray<Game::FPawnBunch> Bunches{};
        std::optional<Game::FOwnerMoveState> OwnerMove{};
        while (Connection.Read(Message)) {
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
            if (Message.mType != Game::ENetMessage::PawnBunches || !Game::DecodePawnBunches(Message.mPayload, ServerTimeMicroseconds, Bunches) || (mLastSnapshotTime && ServerTimeMicroseconds <= *mLastSnapshotTime)) {
                Error = Message.mType == Game::ENetMessage::Rejected ? Message.mPayload : "The server sent invalid pawn channel bunches.";
                return false;
            }
            for (const auto& Bunch : Bunches) {
                if (!ApplyPawnBunch(World, Bunch)) {
                    Error = "Cannot apply a pawn channel bunch.";
                    return false;
                }
            }
            mLastSnapshotTime = ServerTimeMicroseconds;
        }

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

        const auto& SpawnTransform{State.mMovement.mTransform};
        mPawnChannels.emplace(Bunch.mChannelId, FPawnChannel{CoreUObject::MakeObjectRef<Engine::APawn>(Pawn), State.mPlayerId, State.mPawnId, State.mMovement, SpawnTransform.mLocation, SpawnTransform.mRotation});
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

        Engine::APawn* Pawn{};
        if (State.mPawnChannelId != 0) {
            const auto Channel{mPawnChannels.find(State.mPawnChannelId)};
            Pawn = Channel != mPawnChannels.end() ? Channel->second.mPawn.Get() : nullptr;
            if (Pawn == nullptr) {
                return false;
            }
        }
        if (!Controller->ApplyReplicatedPawn(Pawn)) {
            return false;
        }
        if (Pawn != nullptr) {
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
        const bool WasGrounded{Movement->IsMovingOnGround()};
        if (!Movement->ApplyMoveState(State.mState)) {
            return false;
        }

        bool AllowPrediction{mHasPredictionPhysics};
        for (auto& Pending : mPendingMoves) {
            AllowPrediction = AllowPrediction && !Pending.mMove.mJump;
            PredictMove(Pending, *Movement, AllowPrediction);
        }

        const FVector Correction{PreviousLocation - Pawn->GetActorLocation()};
        const FVector PresentationOffset{mOwnerPresentationOffset + Correction};
        mOwnerPresentationOffset = WasGrounded && Movement->IsMovingOnGround() && Correction.LengthSquared() < OwnerCorrectionSnapDistanceSquared && PresentationOffset.LengthSquared() < OwnerCorrectionSnapDistanceSquared ? PresentationOffset : FVector{};
        return true;
    }

    void FClientSession::ResetPrediction() {
        mPendingMoves.clear();
        mUnsentMoves.clear();
        mLastOwnerMoveState.reset();
        mLastRecordedMove = 0;
        mLastSentMove = 0;
        mLastJumpMove = 0;
        mLastMoveDirection = {};
        mOwnerPresentationOffset = {};
        mLastMoveSprint = false;
        mMoveAccumulator = {};
        mNextMoveTime = {};
        mMoveBatchDeadline = {};
    }

    void FClientSession::PredictMove(FPendingMove& Move, Engine::UCharacterMovementComponent& Movement, bool AllowPrediction) {
        Move.mPredictedState.reset();
        if (AllowPrediction && Movement.IsMovingOnGround()) {
            Movement.SetSprinting(Move.mMove.mSprint);
            Movement.SimulateNetworkMove(Game::PlayerMoveStep, Move.mMove.mDirection);
            Move.mPredictedState = Movement.GetMoveState();
        }
    }

    void FClientSession::UpdateTransforms(float DeltaTime) {
        const float OwnedAlpha{std::clamp(DeltaTime * 25.0f, 0.0f, 1.0f)};
        const float MeshAlpha{std::clamp(DeltaTime / MeshSmoothingTime, 0.0f, 1.0f)};
        for (auto& [ChannelId, Channel] : mPawnChannels) {
            auto* Pawn{Channel.mPawn.Get()};
            if (Pawn == nullptr) {
                continue;
            }
            const auto& Target{Channel.mServerMovement.mTransform};
            const FTransform Current{Pawn->GetActorTransform()};
            if (ChannelId == mOwnedPawnChannelId) {
                FTransform Transform{Current};
                if (!mLastOwnerMoveState) {
                    Transform = {Current.mLocation.Lerp(Target.mLocation, OwnedAlpha), Current.mRotation.Nlerp(Target.mRotation, OwnedAlpha), Target.mScale};
                    Pawn->SetActorTransform(Transform);
                }
                Channel.mVisualLocation = Transform.mLocation;
                Channel.mVisualRotation = Transform.mRotation;
                continue;
            }

            if (!Current.Equals(Target)) {
                Pawn->SetActorTransform(Target);
            }
            if (auto* Movement{Game::FindNetworkCharacterMovement(Pawn)}) {
                Movement->ApplyReplicatedMovement(Channel.mServerMovement.mVelocity, Channel.mServerMovement.mMode);
            }

            Channel.mVisualLocation = Channel.mVisualLocation.Lerp(Target.mLocation, MeshAlpha);
            Channel.mVisualRotation = Channel.mVisualRotation.Slerp(Target.mRotation, MeshAlpha);
            if (Channel.mVisualLocation.Equals(Target.mLocation) && Channel.mVisualRotation.Equals(Target.mRotation)) {
                Channel.mVisualLocation = Target.mLocation;
                Channel.mVisualRotation = Target.mRotation;
                SetMeshRenderTransformOffset(*Pawn, FTransform{});
                continue;
            }

            const FQuat RotationOffset{(Channel.mVisualRotation * Target.mRotation.Inverse()).Normalized()};
            const FVector TranslationOffset{Channel.mVisualLocation - RotationOffset.RotateVector(Target.mLocation)};
            SetMeshRenderTransformOffset(*Pawn, {TranslationOffset, RotationOffset, FVector{1.0f, 1.0f, 1.0f}});
        }
    }

    void FClientSession::TickPresentation(Engine::UWorld& World, float DeltaTime) {
        Engine::UWorld::FDispatchScope Scope{&World};
        const float Alpha{std::clamp(DeltaTime / MeshSmoothingTime, 0.0f, 1.0f)};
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
            if (Move.mJump) {
                mLastJumpMove = Move.mSequence;
            }
            mLastMoveDirection = Move.mDirection;
            mLastMoveSprint = Move.mSprint;
            mMoveAccumulator -= Game::PlayerMoveStep;
            auto& Pending{mPendingMoves.emplace_back(FPendingMove{Move})};
            PredictMove(Pending, *Movement, mHasPredictionPhysics && mLastJumpMove <= mLastOwnerMoveState->mAcknowledgedMove);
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
