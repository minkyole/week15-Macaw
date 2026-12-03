#pragma once

#include "CoreUObject/TObjectRef.h"
#include "Network/NetProtocol.h"

#include <chrono>
#include <unordered_map>

namespace Core {
    class FInput;
}

namespace Engine {
    class ACameraActor;
    class APawn;
    class UWorld;
}

namespace Game {

    class FNetConnection;

    class FClientSession {
    private:
        struct FReplica {
            CoreUObject::TObjectRef<Engine::APawn> mPawn{};
            Core::FGuid mPawnId{Core::FGuid::Null()};
            FTransform mTarget{};
        };

    public:
        bool Start(Engine::UWorld& World, Uint64 PlayerId);
        bool Tick(Engine::UWorld& World, Game::FNetConnection& Connection, const Core::FInput& Input, float DeltaTime, Core::FString& Error);

    private:
        bool ApplyPawnSnapshot(Engine::UWorld& World, std::span<const Game::FPawnState> Pawns);
        void UpdateTransforms(float DeltaTime);
        bool UpdateLocalPlayer(Game::FNetConnection& Connection, const Core::FInput& Input);

    private:
        std::unordered_map<Uint64, Game::FClientSession::FReplica> mReplicas{};
        CoreUObject::TObjectRef<Engine::ACameraActor> mCamera{};
        std::chrono::steady_clock::time_point mNextMoveTime{};
        Uint64 mPlayerId{};
        float mViewYaw{};
        float mViewPitch{-18.0f};
        bool mViewInitialized{};
        bool mPendingJump{};
    };

}
