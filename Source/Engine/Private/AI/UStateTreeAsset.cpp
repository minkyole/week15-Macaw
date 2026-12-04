#include "Engine/AI/UStateTreeAsset.h"

#include "Asset/FAssetManager.h"
#include "Core/Archive.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_map>
#include <unordered_set>

namespace Engine {

    namespace {
        constexpr Uint32 MaxStates{512};
        constexpr Uint32 MaxKeys{128};
        constexpr Uint32 MaxTransitionsPerState{64};
        constexpr Uint32 FlatStateTreeVersion{1};
        constexpr Uint32 HierarchicalStateTreeVersion{2};
        constexpr Uint32 StateColorVersion{3};

        void SerializeItem(Core::FArchive& Archive, FStateTreeKey& Key);
        void SerializeItem(Core::FArchive& Archive, FStateTreeTransition& Transition);
        void SerializeItem(Core::FArchive& Archive, FStateTreeState& State, Uint32 Version);

        template <typename T, typename... Args>
        void SerializeItems(Core::FArchive& Archive, const char* Name, Core::TArray<T>& Items, Uint32 Limit, Args... ItemArgs) {
            Uint32 Count{static_cast<Uint32>(Items.size())};
            if (!Archive.BeginArray(Name, Count)) {
                Archive.SetError(std::format("Missing StateTree array: {}", Name));
                return;
            }
            if (Count > Limit) {
                Archive.SetError(std::format("Too many StateTree entries in {}", Name));
                Archive.EndArray();
                return;
            }
            if (Archive.IsLoading()) {
                Items.resize(Count);
            }
            for (Uint32 Index{}; Index < Count && !Archive.HasError(); ++Index) {
                if (!Archive.BeginObject(std::to_string(Index))) {
                    Archive.SetError(std::format("Invalid StateTree entry in {}", Name));
                    break;
                }
                SerializeItem(Archive, Items[Index], ItemArgs...);
                Archive.EndObject();
            }
            Archive.EndArray();
        }

        template <typename T>
        void SerializeEnum(Core::FArchive& Archive, const char* Name, T& Field) {
            Uint32 Value{static_cast<Uint32>(Field)};
            Archive.Serialize(Name, Value);
            if (Value > 255) {
                Archive.SetError(std::format("Invalid StateTree enum: {}", Name));
            } else {
                Field = static_cast<T>(Value);
            }
        }

        void SerializeItem(Core::FArchive& Archive, FStateTreeKey& Key) {
            Archive.Serialize("Id", Key.mId);
            Archive.Serialize("Name", Key.mName);
            SerializeEnum(Archive, "Type", Key.mType);
            Archive.Serialize("DefaultBoolean", Key.mDefaultBoolean);
        }

        void SerializeItem(Core::FArchive& Archive, FStateTreeTransition& Transition) {
            Archive.Serialize("Id", Transition.mId);
            Archive.Serialize("Target", Transition.mTarget);
            SerializeEnum(Archive, "Trigger", Transition.mTrigger);
            SerializeEnum(Archive, "Condition", Transition.mCondition);
            Archive.Serialize("Key", Transition.mKey);
        }

        void SerializeItem(Core::FArchive& Archive, FStateTreeState& State, Uint32 Version) {
            Archive.Serialize("Id", State.mId);
            Archive.Serialize("Name", State.mName);
            SerializeEnum(Archive, "Task", State.mTask);
            Archive.Serialize("Key", State.mKey);
            Archive.Serialize("Seconds", State.mSeconds);
            Archive.Serialize("Boolean", State.mBoolean);
            Archive.Serialize("GraphX", State.mGraphX);
            Archive.Serialize("GraphY", State.mGraphY);
            SerializeItems(Archive, "Transitions", State.mTransitions, MaxTransitionsPerState);
            if (Version >= HierarchicalStateTreeVersion) {
                Archive.Serialize("Parent", State.mParent);
            }
            if (Version >= StateColorVersion) {
                Archive.Serialize("Color", State.mColor);
            }
        }
    }

    const FStateTreeState* FStateTreeDefinition::FindState(Uint32 Id) const {
        const auto Found{std::ranges::find(mStates, Id, &FStateTreeState::mId)};
        return Found != mStates.end() ? &*Found : nullptr;
    }

    const FStateTreeKey* FStateTreeDefinition::FindKey(Uint32 Id) const {
        const auto Found{std::ranges::find(mKeys, Id, &FStateTreeKey::mId)};
        return Found != mKeys.end() ? &*Found : nullptr;
    }

    Core::TArray<FStateTreeIssue> FStateTreeDefinition::Validate() const {
        Core::TArray<FStateTreeIssue> Issues{};
        if (mStates.size() > MaxStates || mKeys.size() > MaxKeys) {
            Issues.push_back({"The StateTree has too many states or Blackboard keys."});
        }
        if (mEntry == 0 || FindState(mEntry) == nullptr) {
            Issues.push_back({"Choose an entry state."});
        }

        std::unordered_set<Uint32> KeyIds{};
        std::unordered_set<Core::FString> KeyNames{};
        for (const auto& Key : mKeys) {
            if (Key.mId == 0 || !KeyIds.insert(Key.mId).second || Key.mName.empty() || !KeyNames.insert(Key.mName).second
                || Key.mType > EStateTreeKeyType::Boolean) {
                Issues.push_back({std::format("Invalid or duplicate Blackboard key: {}", Key.mName)});
            }
        }

        std::unordered_map<Uint32, Uint32> Parents{};
        std::unordered_set<Uint32> TransitionIds{};
        const auto HasKeyType = [this](Uint32 Id, EStateTreeKeyType Type) {
            const auto* Key{FindKey(Id)};
            return Id != 0 && Key != nullptr && Key->mType == Type;
        };
        for (const auto& State : mStates) {
            if (State.mId == 0 || !Parents.try_emplace(State.mId, State.mParent).second || State.mName.empty()
                || State.mTask > EStateTreeTask::SetBoolean
                || !std::isfinite(State.mGraphX) || !std::isfinite(State.mGraphY) || State.mTransitions.size() > MaxTransitionsPerState) {
                Issues.push_back({std::format("Invalid state: {}", State.mName), State.mId});
            }
            if ((State.mTask == EStateTreeTask::SelectPatrolPoint || State.mTask == EStateTreeTask::MoveTo)
                && !HasKeyType(State.mKey, EStateTreeKeyType::Vector)) {
                Issues.push_back({std::format("{} requires a Vector key.", State.mName), State.mId});
            }
            if (State.mTask == EStateTreeTask::SetBoolean && !HasKeyType(State.mKey, EStateTreeKeyType::Boolean)) {
                Issues.push_back({std::format("{} requires a Boolean key.", State.mName), State.mId});
            }
            if (State.mTask == EStateTreeTask::Wait && (!std::isfinite(State.mSeconds) || State.mSeconds < 0.0f)) {
                Issues.push_back({std::format("{} requires a finite, non-negative duration.", State.mName), State.mId});
            }
            for (const auto& Transition : State.mTransitions) {
                if (Transition.mId == 0 || !TransitionIds.insert(Transition.mId).second || Transition.mTarget == 0
                    || FindState(Transition.mTarget) == nullptr || Transition.mTrigger > EStateTreeTrigger::Tick
                    || Transition.mCondition > EStateTreeCondition::BooleanFalse) {
                    Issues.push_back({std::format("{} has an invalid transition or missing target.", State.mName), State.mId, Transition.mId});
                }
                const auto Condition{Transition.mCondition};
                const auto KeyType{Condition == EStateTreeCondition::VectorSet ? EStateTreeKeyType::Vector : EStateTreeKeyType::Boolean};
                if (Condition != EStateTreeCondition::Always && !HasKeyType(Transition.mKey, KeyType)) {
                    Issues.push_back({std::format("{} has a transition with an incompatible Blackboard key.", State.mName), State.mId, Transition.mId});
                }
            }
        }
        for (const auto& State : mStates) {
            if (State.mParent != 0 && !Parents.contains(State.mParent)) {
                Issues.push_back({std::format("{} has a missing parent state.", State.mName), State.mId});
                continue;
            }
            Uint32 Parent{State.mParent};
            for (std::size_t Depth{}; Parent != 0; ++Depth) {
                if (Parent == State.mId || Depth >= Parents.size()) {
                    Issues.push_back({std::format("{} has a cyclic parent hierarchy.", State.mName), State.mId});
                    break;
                }
                const auto Ancestor{Parents.find(Parent)};
                if (Ancestor == Parents.end()) {
                    break;
                }
                Parent = Ancestor->second;
            }
        }
        return Issues;
    }

    FStateTreeDefinition FStateTreeDefinition::MakePatrol(float ArrivalPause, float RetryPause, bool StartWithWait) {
        FStateTreeDefinition Definition{};
        constexpr Uint32 SelectPoint{1};
        constexpr Uint32 MoveToPoint{2};
        constexpr Uint32 Wait{3};
        constexpr Uint32 Retry{4};
        Definition.mEntry = StartWithWait ? Wait : SelectPoint;
        Definition.mKeys = {{1, "Destination", EStateTreeKeyType::Vector}};
        Definition.mStates = {
            {SelectPoint, "Select patrol point", EStateTreeTask::SelectPatrolPoint, 1, 0.0f, false, 30.0f, 180.0f,
                {{1, MoveToPoint, EStateTreeTrigger::Succeeded}, {2, Retry, EStateTreeTrigger::Failed}}},
            {MoveToPoint, "Move to destination", EStateTreeTask::MoveTo, 1, 0.0f, false, 315.0f, 180.0f,
                {{3, Wait, EStateTreeTrigger::Succeeded}, {4, Retry, EStateTreeTrigger::Failed}}},
            {Wait, StartWithWait ? "Wait" : "Wait at destination", EStateTreeTask::Wait, 0, ArrivalPause, false, 600.0f, 45.0f,
                {{5, SelectPoint, EStateTreeTrigger::Succeeded}}},
            {Retry, "Wait after failure", EStateTreeTask::Wait, 0, RetryPause, false, 600.0f, 315.0f,
                {{6, SelectPoint, EStateTreeTrigger::Succeeded}}}
        };
        return Definition;
    }

    void UStateTreeAsset::Serialize(Core::FArchive& Archive) {
        CoreUObject::UObject::Serialize(Archive);
        Uint32 Version{StateColorVersion};
        Archive.Serialize("StateTreeVersion", Version);
        if (Version < FlatStateTreeVersion || Version > StateColorVersion) {
            Archive.SetError("Unsupported StateTree version.");
            return;
        }

        FStateTreeDefinition Definition{!Archive.IsLoading() && mDefinition ? *mDefinition : FStateTreeDefinition{}};
        Archive.Serialize("Entry", Definition.mEntry);
        SerializeItems(Archive, "Blackboard", Definition.mKeys, MaxKeys);
        SerializeItems(Archive, "States", Definition.mStates, MaxStates, Version);
        if (Archive.HasError()) {
            return;
        }
        const auto Issues{Definition.Validate()};
        if (!Issues.empty()) {
            Archive.SetError(Issues.front().mMessage);
            return;
        }
        if (Archive.IsLoading()) {
            mDefinition = std::make_shared<const FStateTreeDefinition>(std::move(Definition));
        }
    }

    std::shared_ptr<const FStateTreeDefinition> UStateTreeAsset::GetDefinition() const {
        return mDefinition;
    }

    void UStateTreeAsset::SetDefinition(std::shared_ptr<const FStateTreeDefinition> Definition) {
        mDefinition = std::move(Definition);
    }

    bool UStateTreeAsset::RegisterAssetType(Asset::FAssetManager& Assets) {
        Asset::FAssetTypeHandler Handler{};
        Handler.mClass = StaticClass();
        Handler.mDefaultName = "StateTree";
        Handler.mInitialize = [](CoreUObject::UObject& Object) {
            static_cast<UStateTreeAsset&>(Object).SetDefinition(std::make_shared<const FStateTreeDefinition>(FStateTreeDefinition::MakePatrol()));
        };
        return Assets.RegisterAssetType(Asset::EAssetType::StateTree, std::move(Handler));
    }

}
