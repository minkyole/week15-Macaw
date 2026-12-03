#pragma once

#include "CoreUObject/TObjectRef.h"
#include "Network/NetProtocol.h"

#include <chrono>
#include <unordered_map>

namespace Core {
    class FInput;
}

namespace Engine {
    class APawn;
    class UWorld;
}

namespace Game {

    class ALocalNetworkPlayerController;
    class FNetConnection;

    class FClientSession {
    private:
        struct FPawnChannel {
            CoreUObject::TObjectRef<Engine::APawn> mPawn{};
            Uint64 mPlayerId{};
            Core::FGuid mPawnId{Core::FGuid::Null()};
            FTransform mTarget{};
        };

    public:
        bool Start(Engine::UWorld& World, Uint64 PlayerId);
        bool Tick(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime, Core::FString& Error);

    private:
        bool ApplyPawnBunch(Engine::UWorld& World, const Game::FPawnBunch& Bunch);
        bool OpenPawnChannel(Engine::UWorld& World, const Game::FPawnBunch& Bunch);
        void UpdateTransforms(float DeltaTime);
        bool SendPlayerMove(Game::FNetConnection& Connection);

    private:
        std::unordered_map<Uint32, Game::FClientSession::FPawnChannel> mPawnChannels{};
        CoreUObject::TObjectRef<Game::ALocalNetworkPlayerController> mLocalPlayerController{};
        std::chrono::steady_clock::time_point mNextMoveTime{};
        Uint64 mPlayerId{};
        Uint32 mOwnedPawnChannelId{};
        Uint32 mLastPawnChannelId{};
    };

}
