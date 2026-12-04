#pragma once

#include "Core/Types.h"
#include "CoreUObject/UObject.h"
#include "UStateTreeAsset.generated.h"

namespace Asset {
    class FAssetManager;
}

namespace Engine {

    enum class EStateTreeKeyType : Uint8 { Vector, Boolean };
    enum class EStateTreeTask : Uint8 { SelectPatrolPoint, MoveTo, Wait, SetBoolean };
    enum class EStateTreeTrigger : Uint8 { Succeeded, Failed, Tick };
    enum class EStateTreeCondition : Uint8 { Always, VectorSet, BooleanTrue, BooleanFalse };

    struct FStateTreeKey {
        Uint32 mId{};
        Core::FString mName{};
        EStateTreeKeyType mType{};
        bool mDefaultBoolean{};
    };

    struct FStateTreeTransition {
        Uint32 mId{};
        Uint32 mTarget{};
        EStateTreeTrigger mTrigger{};
        EStateTreeCondition mCondition{};
        Uint32 mKey{};
    };

    struct FStateTreeState {
        static constexpr Uint32 DefaultColor{0xFFFFFFFF};

        Uint32 mId{};
        Core::FString mName{};
        EStateTreeTask mTask{EStateTreeTask::Wait};
        Uint32 mKey{};
        float mSeconds{0.6f};
        bool mBoolean{};
        float mGraphX{};
        float mGraphY{};
        Core::TArray<FStateTreeTransition> mTransitions{};
        Uint32 mParent{};
        Uint32 mColor{DefaultColor}; ///< Editor display color in 0xRRGGBB format, or DefaultColor.
    };

    struct FStateTreeIssue {
        Core::FString mMessage{};
        Uint32 mState{};
        Uint32 mTransition{};
    };

    struct FStateTreeDefinition {
        Uint32 mEntry{};
        Core::TArray<FStateTreeKey> mKeys{};
        Core::TArray<FStateTreeState> mStates{};

        const FStateTreeState* FindState(Uint32 Id) const;
        const FStateTreeKey* FindKey(Uint32 Id) const;
        Core::TArray<FStateTreeIssue> Validate() const;
        static FStateTreeDefinition MakePatrol(float ArrivalPause = 0.6f, float RetryPause = 0.4f, bool StartWithWait = false);
    };

    UCLASS()
    class UStateTreeAsset final : public CoreUObject::UObject {
        GENERATED_BODY()

    public:
        void Serialize(Core::FArchive& Archive) override;
        std::shared_ptr<const FStateTreeDefinition> GetDefinition() const;
        void SetDefinition(std::shared_ptr<const FStateTreeDefinition> Definition);
        static bool RegisterAssetType(Asset::FAssetManager& Assets);

    private:
        std::shared_ptr<const FStateTreeDefinition> mDefinition{};
    };

}
