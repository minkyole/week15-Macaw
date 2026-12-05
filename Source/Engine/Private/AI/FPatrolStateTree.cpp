#include "Engine/AI/FPatrolStateTree.h"

#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/Component/UPathFollowingComponent.h"

namespace Engine {

    bool FPatrolStateTree::Start(std::shared_ptr<const FStateTreeDefinition> Definition) {
        *this = {};
        if (Definition == nullptr || Definition->FindState(Definition->mEntry) == nullptr) {
            return false;
        }
        mDefinition = std::move(Definition);
        mState = mDefinition->FindState(mDefinition->mEntry);
        for (const auto& Key : mDefinition->mKeys) {
            mBlackboard.mValues.emplace(Key.mId, Key.mType == EStateTreeKeyType::Boolean ? FStateTreeValue{Key.mDefaultBoolean} : FStateTreeValue{});
        }
        mDebug = {mState->mId, 0, "Started at entry state"};
        return true;
    }

    void FPatrolStateTree::Tick(std::span<const FVector, 3> PatrolPoints, UCharacterMovementComponent& Movement,
        UPathFollowingComponent& PathFollowing, float DeltaTime) {
        if (mState == nullptr || mDebug.mFinished) {
            return;
        }

        const bool WasMoving{mState->mTask == EStateTreeTask::MoveTo && !mEnteringState};
        if (TryTransition(EStateTreeTrigger::Tick, "Tick condition passed")) {
            if (WasMoving) {
                PathFollowing.CancelMove();
                if (Movement.IsMovingOnGround()) {
                    Movement.StopMovementImmediately();
                }
            }
            return;
        }

        ETaskResult Result{ETaskResult::Succeeded};
        switch (mState->mTask) {
            case EStateTreeTask::SelectPatrolPoint:
                mBlackboard.mValues.at(mState->mKey) = PatrolPoints[mBlackboard.mNextPointIndex];
                mBlackboard.mNextPointIndex = (mBlackboard.mNextPointIndex + 1) % PatrolPoints.size();
                mTaskReason = "Selected next patrol point";
                break;
            case EStateTreeTask::MoveTo:
                Result = UpdateMove(Movement, PathFollowing, DeltaTime);
                break;
            case EStateTreeTask::Wait:
                mElapsedWait += DeltaTime;
                Result = mElapsedWait >= mState->mSeconds ? ETaskResult::Succeeded : ETaskResult::Running;
                mTaskReason = "Wait completed";
                break;
            case EStateTreeTask::SetBoolean:
                SetBoolean(mState->mKey, mState->mBoolean);
                mTaskReason = "Blackboard value set";
                break;
        }

        if (Result == ETaskResult::Running) {
            mEnteringState = false;
            return;
        }

        const auto Trigger{Result == ETaskResult::Succeeded ? EStateTreeTrigger::Succeeded : EStateTreeTrigger::Failed};
        if (!TryTransition(Trigger, mTaskReason)) {
            mDebug.mReason = mTaskReason;
            mDebug.mFinished = true;
        }
    }

    void FPatrolStateTree::RestartCurrentMove() {
        if (mState != nullptr && mState->mTask == EStateTreeTask::MoveTo) {
            mEnteringState = true;
        }
    }

    FPatrolStateTree::ETaskResult FPatrolStateTree::UpdateMove(UCharacterMovementComponent& Movement,
        UPathFollowingComponent& PathFollowing, float DeltaTime) {
        if (mEnteringState) {
            const auto* Destination{std::get_if<FVector>(&mBlackboard.mValues.at(mState->mKey))};
            if (Destination == nullptr) {
                mTaskReason = "Destination is unset";
                return ETaskResult::Failed;
            }
            if (!PathFollowing.RequestMove(Movement, *Destination)) {
                mTaskReason = "Path request failed";
                return ETaskResult::Failed;
            }
        }

        const auto Status{PathFollowing.Advance(Movement, DeltaTime)};
        if (Status == EPathFollowingStatus::Moving) {
            return ETaskResult::Running;
        }
        if (Status == EPathFollowingStatus::Arrived) {
            mTaskReason = "Arrived at destination";
            return ETaskResult::Succeeded;
        }

        if (Movement.IsMovingOnGround()) {
            Movement.StopMovementImmediately();
        }
        mTaskReason = Status == EPathFollowingStatus::Blocked ? "Movement blocked" : "Movement cancelled";
        return ETaskResult::Failed;
    }

    bool FPatrolStateTree::TryTransition(EStateTreeTrigger Trigger, std::string_view Reason) {
        for (const auto& Transition : mState->mTransitions) {
            if (Transition.mTrigger != Trigger || !PassesCondition(Transition)) {
                continue;
            }
            mState = mDefinition->FindState(Transition.mTarget);
            mElapsedWait = 0.0f;
            mEnteringState = true;
            mDebug = {mState->mId, Transition.mId, Reason};
            return true;
        }
        return false;
    }

    bool FPatrolStateTree::PassesCondition(const FStateTreeTransition& Transition) const {
        if (Transition.mCondition == EStateTreeCondition::Always) {
            return true;
        }
        const auto& Value{mBlackboard.mValues.at(Transition.mKey)};
        if (Transition.mCondition == EStateTreeCondition::VectorSet) {
            return std::holds_alternative<FVector>(Value);
        }
        const auto* Boolean{std::get_if<bool>(&Value)};
        return Boolean != nullptr && *Boolean == (Transition.mCondition == EStateTreeCondition::BooleanTrue);
    }

    const FPatrolBlackboard& FPatrolStateTree::GetBlackboard() const {
        return mBlackboard;
    }

    const FStateTreeDebugState& FPatrolStateTree::GetDebugState() const {
        return mDebug;
    }

    const FStateTreeDefinition* FPatrolStateTree::GetDefinition() const {
        return mDefinition.get();
    }

    bool FPatrolStateTree::SetBoolean(Uint32 Key, bool Value) {
        const auto Found{mBlackboard.mValues.find(Key)};
        if (Found == mBlackboard.mValues.end() || !std::holds_alternative<bool>(Found->second)) {
            return false;
        }
        Found->second = Value;
        return true;
    }

    bool FPatrolStateTree::SetVector(Uint32 Key, const FVector& Value) {
        const auto Found{mBlackboard.mValues.find(Key)};
        const auto* Definition{mDefinition != nullptr ? mDefinition->FindKey(Key) : nullptr};
        if (Found == mBlackboard.mValues.end() || Definition == nullptr
            || Definition->mType != EStateTreeKeyType::Vector || !Value.IsFinite()) {
            return false;
        }
        Found->second = Value;
        return true;
    }

    bool FPatrolStateTree::GetBoolean(Uint32 Key) const {
        const auto Found{mBlackboard.mValues.find(Key)};
        const auto* Value{Found != mBlackboard.mValues.end() ? std::get_if<bool>(&Found->second) : nullptr};
        return Value != nullptr && *Value;
    }

}
