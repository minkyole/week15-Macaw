#pragma once

#include "Core/Math/FVector.h"
#include "Engine/AI/UStateTreeAsset.h"

#include <span>
#include <string_view>
#include <variant>

namespace Engine {

    class UCharacterMovementComponent;
    class UPathFollowingComponent;

    using FStateTreeValue = std::variant<std::monostate, FVector, bool>;

    struct FPatrolBlackboard {
        Core::TMap<Uint32, FStateTreeValue> mValues{};
        std::size_t mNextPointIndex{};
    };

    struct FStateTreeDebugState {
        Uint32 mActiveState{};
        Uint32 mLastTransition{};
        std::string_view mReason{};
        bool mFinished{};
    };

    class FPatrolStateTree {
    public:
        bool Start(std::shared_ptr<const FStateTreeDefinition> Definition);
        void Tick(std::span<const FVector, 3> PatrolPoints, UCharacterMovementComponent& Movement,
            UPathFollowingComponent& PathFollowing, float DeltaTime);
        void RestartCurrentMove();

        const FPatrolBlackboard& GetBlackboard() const;
        const FStateTreeDebugState& GetDebugState() const;
        const FStateTreeDefinition* GetDefinition() const;
        bool SetBoolean(Uint32 Key, bool Value);
        bool SetVector(Uint32 Key, const FVector& Value);
        bool GetBoolean(Uint32 Key) const;

    private:
        enum class ETaskResult { Running, Succeeded, Failed };

        ETaskResult UpdateMove(UCharacterMovementComponent& Movement, UPathFollowingComponent& PathFollowing, float DeltaTime);
        bool TryTransition(EStateTreeTrigger Trigger, std::string_view Reason);
        bool PassesCondition(const FStateTreeTransition& Transition) const;

        std::shared_ptr<const FStateTreeDefinition> mDefinition{};
        const FStateTreeState* mState{};
        FPatrolBlackboard mBlackboard{};
        FStateTreeDebugState mDebug{};
        std::string_view mTaskReason{};
        float mElapsedWait{};
        bool mEnteringState{true};
    };

}
