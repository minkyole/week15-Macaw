#include "FClientSession.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/FReflectionRegistry.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "CoreUObject/Reflection/UClass.h"
#include "Engine/APawn.h"
#include "Engine/APlayerController.h"
#include "Engine/Component/USkeletalMeshComponent.h"
#include "Engine/Component/UStaticMeshComponent.h"
#include "Engine/UWorld.h"
#include "Network/NetTransport.h"

#include <algorithm>

namespace Game {

    namespace {
        constexpr std::chrono::milliseconds MoveInterval{33};

        bool AddPawnMeshIfNeeded(Engine::APawn& Pawn) {
            for (const auto& Component : Pawn.GetComponents()) {
                const auto* Skeletal{CoreUObject::Cast<Engine::USkeletalMeshComponent>(Component.get())};
                if (CoreUObject::Cast<Engine::UStaticMeshComponent>(Component.get()) != nullptr || (Skeletal != nullptr && Skeletal->GetSkeletalMesh() != nullptr)) {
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
            if (Pawn != nullptr && (!AddPawnMeshIfNeeded(*Pawn) || !Pawn->SetActorTransform(State.mTransform))) {
                World.DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Pawn));
                return nullptr;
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
        mNextMoveTime = {};
        mLastSnapshotTime.reset();
        return true;
    }

    bool FClientSession::Tick(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime, Core::FString& Error) {
        if (!Connection.Poll()) {
            Error = "Disconnected from the server.";
            return false;
        }

        Game::FNetMessage Message{};
        Core::TArray<Game::FPawnBunch> Bunches{};
        while (Connection.Read(Message)) {
            if (Message.mType == Game::ENetMessage::PlayerControllerState) {
                Game::FPlayerControllerState State{};
                if (!Game::DecodePlayerControllerState(Message.mPayload, State) || !ApplyPlayerControllerState(State)) {
                    Error = "The server sent an invalid player controller state.";
                    return false;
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
        if (!World.Input(Input, DeltaTime)) {
            Error = "Cannot route input to the local player controller.";
            return false;
        }
        if (!SendPlayerMove(Connection)) {
            Error = "Cannot queue player movement input.";
            return false;
        }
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
            }
            if (auto* Pawn{Channel->second.mPawn.Get()}) {
                World.DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Pawn));
            }
            mPawnChannels.erase(Channel);
        } else {
            Channel->second.mTarget = Bunch.mState.mTransform;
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

        mPawnChannels.emplace(Bunch.mChannelId, FPawnChannel{CoreUObject::MakeObjectRef<Engine::APawn>(Pawn), State.mPlayerId, State.mPawnId, State.mTransform});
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

        mOwnedPawnChannelId = State.mPawnChannelId;
        mNextMoveTime = {};
        return true;
    }

    void FClientSession::UpdateTransforms(float DeltaTime) {
        const float Alpha{std::clamp(DeltaTime * 25.0f, 0.0f, 1.0f)};
        for (const auto& [ChannelId, Channel] : mPawnChannels) {
            if (auto* Pawn{Channel.mPawn.Get()}) {
                const FTransform Current{Pawn->GetActorTransform()};
                const FTransform& Target{Channel.mTarget};
                const FTransform Transform{Current.mLocation.Lerp(Target.mLocation, Alpha), Current.mRotation.Nlerp(Target.mRotation, Alpha), Target.mScale};
                Pawn->SetActorTransform(Transform);
            }
        }
    }

    bool FClientSession::SendPlayerMove(Game::FNetConnection& Connection) {
        auto* Controller{mLocalPlayerController.Get()};
        const auto Now{std::chrono::steady_clock::now()};
        if (Controller == nullptr || Controller->GetPawn() == nullptr || mOwnedPawnChannelId == 0 || Now < mNextMoveTime || Connection.HasPendingSend()) {
            return true;
        }

        const auto Payload{Game::EncodePlayerMove({mOwnedPawnChannelId, Controller->GetClientMoveDirection(), Controller->ConsumeClientJumpInput()})};
        mNextMoveTime = Now + MoveInterval;
        return Connection.Queue(Game::ENetMessage::MoveInput, Payload) && Connection.Flush();
    }

}
