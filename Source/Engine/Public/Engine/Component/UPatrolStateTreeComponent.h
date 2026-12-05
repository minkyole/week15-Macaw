#pragma once

#include "Core/Types.h"
#include "CoreUObject/TObjectRef.h"
#include "Engine/AI/FPatrolStateTree.h"
#include "Engine/Component/UActorComponent.h"
#include "UPatrolStateTreeComponent.generated.h"

namespace Engine {

    class UCharacterMovementComponent;

    UCLASS()
    class UPatrolStateTreeComponent final : public Engine::UActorComponent {
        GENERATED_BODY()

    public:
        UPatrolStateTreeComponent();

        void BeginPlay() override;
        void Tick(float DeltaTime) override;
        void EndPlay() override;

        static UPatrolStateTreeComponent* AddRuntimePatrol(AActor& Actor, const Core::TStaticArray<FVector, 3>& PointOffsets);
        void SetPatrolPaused(bool Paused);
        bool IsPatrolMoving() const;

        const Core::FString& GetStateTreePath() const;
        const Core::FGuid& GetStateTreeAssetId() const;
        const FPatrolStateTree& GetStateTree() const;
        bool SetBlackboardBoolean(Uint32 Key, bool Value);
        bool SetBlackboardVector(Uint32 Key, const FVector& Value);
        bool GetBlackboardBoolean(Uint32 Key) const;
        bool StartResidentRoutine();

    private:
        UPROPERTY(Edit, Serialize, Category = "Patrol", Meta = (AssetType = "StateTree"))
        Core::FString mStateTreePath{};

        UPROPERTY(Edit, Serialize, Category = "Patrol")
        FVector mFirstPatrolPoint{};

        UPROPERTY(Edit, Serialize, Category = "Patrol")
        FVector mSecondPatrolPoint{};

        UPROPERTY(Edit, Serialize, Category = "Patrol")
        FVector mThirdPatrolPoint{};

        UPROPERTY(Edit, Serialize, Category = "Patrol")
        float mArrivalPause{0.6f};

        UPROPERTY(Edit, Serialize, Category = "Patrol")
        float mRetryPause{0.4f};

        Core::TStaticArray<FVector, 3> mPatrolPoints{};
        Core::FGuid mStateTreeAssetId{Core::FGuid::Null()};
        Engine::FPatrolStateTree mStateTree{};
        CoreUObject::TObjectRef<Engine::UPathFollowingComponent> mPathFollowing{};
        CoreUObject::TObjectRef<Engine::UCharacterMovementComponent> mMovement{};
        bool mRuntimePatrol{};
    };

}
