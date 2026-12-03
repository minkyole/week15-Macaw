#include "FClientSession.h"
#include "Core/Input.h"
#include "Core/Math/FRotator.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/FReflectionRegistry.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/ACameraActor.h"
#include "Engine/APawn.h"
#include "Engine/APlayerStart.h"
#include "Engine/Component/USkeletalMeshComponent.h"
#include "Engine/Component/UStaticMeshComponent.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"
#include "Network/NetTransport.h"

#include <algorithm>
#include <cmath>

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

    bool FClientSession::Start(Engine::UWorld& World, Uint64 PlayerId) {
        const auto* Level{World.GetPersistentLevel()};
        if (Level == nullptr) {
            return false;
        }

        auto* Camera{CoreUObject::Cast<Engine::ACameraActor>(World.SpawnActor(Engine::ACameraActor::StaticClass()))};
        if (Camera == nullptr || !World.SetActiveCamera(Camera->GetCameraComponent())) {
            return false;
        }

        FVector Focus{};
        for (const auto& Actor : Level->GetActors()) {
            if (const auto* Start{CoreUObject::Cast<Engine::APlayerStart>(Actor.get())}) {
                Focus = Start->GetActorLocation();
                break;
            }
        }
        Camera->SetActorTransform(FTransform{Focus + FVector{-8.0f, 0.0f, 5.0f}, FQuat{FRotator{-28.0f, 0.0f, 0.0f}}, FVector{1.0f, 1.0f, 1.0f}});
        mPawnChannels.clear();
        mCamera = Camera;
        mPlayerId = PlayerId;
        mOwnedPawnChannelId = 0;
        mLastPawnChannelId = 0;
        mNextMoveTime = {};
        mViewInitialized = false;
        mPendingJump = false;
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
            if (Message.mType != Game::ENetMessage::PawnBunches || !Game::DecodePawnBunches(Message.mPayload, Bunches)) {
                Error = Message.mType == Game::ENetMessage::Rejected ? Message.mPayload : "The server sent invalid pawn channel bunches.";
                return false;
            }
            for (const auto& Bunch : Bunches) {
                if (!ApplyPawnBunch(World, Bunch)) {
                    Error = "Cannot apply a pawn channel bunch.";
                    return false;
                }
            }
        }

        UpdateTransforms(DeltaTime);
        if (!UpdateLocalPlayer(Connection, Input)) {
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
            if (auto* Pawn{Channel->second.mPawn.Get()}) {
                World.DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Pawn));
            }
            mPawnChannels.erase(Channel);
            if (mOwnedPawnChannelId == Bunch.mChannelId) {
                mOwnedPawnChannelId = 0;
                mPendingJump = false;
            }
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
        if (State.mPlayerId == mPlayerId) {
            mOwnedPawnChannelId = Bunch.mChannelId;
        }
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

    bool FClientSession::UpdateLocalPlayer(Game::FNetConnection& Connection, const Core::FInput& Input) {
        const auto Owner{mPawnChannels.find(mOwnedPawnChannelId)};
        auto* Camera{mCamera.Get()};
        if (Owner == mPawnChannels.end() || Camera == nullptr) {
            return true;
        }

        const auto* Pawn{Owner->second.mPawn.Get()};
        if (Pawn == nullptr) {
            return true;
        }
        if (!mViewInitialized) {
            mViewYaw = FRotator{Pawn->GetActorTransform().mRotation}.yaw;
            mViewPitch = -18.0f;
            mViewInitialized = true;
        }

        const bool Focused{Input.IsGameInputEnabled()};
        if (Focused && Input.IsDown(Core::EKey::MouseRight, Core::EInputRoute::Game)) {
            const FVector2 Delta{Input.GetMouseDelta(Core::EInputRoute::Game)};
            mViewYaw = std::remainder(mViewYaw + Delta.x * 0.2f, 360.0f);
            mViewPitch = std::clamp(mViewPitch - Delta.y * 0.2f, -65.0f, 30.0f);
        }
        const FQuat ViewRotation{FRotator{mViewPitch, mViewYaw, 0.0f}};
        const FVector Focus{Pawn->GetActorLocation() + FVector{0.0f, 0.0f, 0.65f}};
        Camera->SetActorTransform(FTransform{Focus + ViewRotation.RotateVector(FVector{-5.0f, 0.0f, 0.0f}), ViewRotation, FVector{1.0f, 1.0f, 1.0f}});

        mPendingJump = Focused && (mPendingJump || Input.WasPressed(Core::EKey::Space, Core::EInputRoute::Game));
        const auto Now{std::chrono::steady_clock::now()};
        if (Now < mNextMoveTime || Connection.HasPendingSend()) {
            return true;
        }

        FVector Direction{};
        if (Focused) {
            const float Forward{static_cast<float>(Input.IsDown(Core::EKey::W, Core::EInputRoute::Game)) - static_cast<float>(Input.IsDown(Core::EKey::S, Core::EInputRoute::Game))};
            const float Right{static_cast<float>(Input.IsDown(Core::EKey::D, Core::EInputRoute::Game)) - static_cast<float>(Input.IsDown(Core::EKey::A, Core::EInputRoute::Game))};
            Direction = FQuat{FRotator{0.0f, mViewYaw, 0.0f}}.RotateVector(FVector{Forward, Right, 0.0f}.ClampedLength(1.0f));
        }

        const auto Payload{Game::EncodePlayerMove({Direction, mPendingJump})};
        mPendingJump = false;
        mNextMoveTime = Now + MoveInterval;
        return Connection.Queue(Game::ENetMessage::MoveInput, Payload);
    }

}
