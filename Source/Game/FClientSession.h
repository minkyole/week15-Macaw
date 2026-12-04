#pragma once

#include "CoreUObject/TObjectRef.h"
#include "Network/NetProtocol.h"

#include <chrono>
#include <optional>
#include <unordered_map>

namespace Core {
    class FInput;
}

namespace Engine {
    class APawn;
    class APlayerController;
    class UWorld;
}

namespace Game {

    class FNetConnection;

    class FClientSession {
    private:
        struct FPawnChannel {
            CoreUObject::TObjectRef<Engine::APawn> mPawn{};
            Uint64 mPlayerId{};
            Core::FGuid mPawnId{Core::FGuid::Null()};
            FTransform mServerTransform{};
            FVector mVisualLocation{};
            FQuat mVisualRotation{};
        };

    public:
        bool Start(Engine::UWorld& World, const Game::FPlayerControllerState& State);
        bool Tick(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime, Core::FString& Error);

    private:
        bool ApplyPawnBunch(Engine::UWorld& World, const Game::FPawnBunch& Bunch);
        bool OpenPawnChannel(Engine::UWorld& World, const Game::FPawnBunch& Bunch);
        bool ApplyPlayerControllerState(const Game::FPlayerControllerState& State);
        void UpdateTransforms(float DeltaTime);
        bool SendPlayerMove(Game::FNetConnection& Connection);

    private:
        std::unordered_map<Uint32, Game::FClientSession::FPawnChannel> mPawnChannels{};
        CoreUObject::TObjectRef<Engine::APlayerController> mLocalPlayerController{};
        std::chrono::steady_clock::time_point mNextMoveTime{};
        std::optional<Uint64> mLastSnapshotTime{};
        Core::FGuid mServerControllerId{Core::FGuid::Null()};
        Uint32 mOwnedPawnChannelId{};
        Uint32 mLastPawnChannelId{};
    };

}
