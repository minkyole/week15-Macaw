#include "Engine/Component/UPatrolStateTreeComponent.h"

#include "Asset/FAssetManager.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/ACharacter.h"
#include "Engine/Component/UPathFollowingComponent.h"
#include "Engine/Navigation/ARecastNavMesh.h"
#include "Engine/Navigation/UNavigationSystem.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <cmath>

namespace Engine {

    UPatrolStateTreeComponent::UPatrolStateTreeComponent() {
        GetPrimaryComponentTick().SetCanEverTick(true);
        GetPrimaryComponentTick().SetTickEnabled(false);
    }

    UPatrolStateTreeComponent* UPatrolStateTreeComponent::AddRuntimePatrol(AActor& Actor,
        const Core::TStaticArray<FVector, 3>& PointOffsets) {
        auto* World{Actor.GetWorld()};
        auto* Capsule{CoreUObject::Cast<UCapsuleComponent>(Actor.GetRootComponent())};
        auto* Navigation{World != nullptr ? World->GetSubsystem<UNavigationSystem>() : nullptr};
        if (!Actor.HasBegunPlay() || Actor.IsPendingDestroy() || Capsule == nullptr || Navigation == nullptr
            || CoreUObject::Cast<APawn>(&Actor) != nullptr || !std::ranges::all_of(PointOffsets, &FVector::IsFinite)) {
            return nullptr;
        }

        bool HasMovement{};
        bool HasPathFollowing{};
        for (const auto& Component : Actor.GetComponents()) {
            if (auto* Runner{CoreUObject::Cast<UPatrolStateTreeComponent>(Component.get())}) {
                return Runner->mRuntimePatrol && Runner->GetStateTree().GetDefinition() != nullptr ? Runner : nullptr;
            }
            HasMovement |= Component->IsA<UCharacterMovementComponent>();
            HasPathFollowing |= Component->IsA<UPathFollowingComponent>();
        }
        if (HasMovement) {
            return nullptr;
        }

        const FVector Origin{Actor.GetActorLocation() - FVector{0.0f, 0.0f, Capsule->GetScaledCapsuleHalfHeight().GetBase()}};
        const Core::TStaticArray<FVector, 3> Points{
            Origin + PointOffsets[0], Origin + PointOffsets[1], Origin + PointOffsets[2]
        };
        if (!std::ranges::all_of(Points, &FVector::IsFinite)) {
            return nullptr;
        }

        if (Navigation->GetDefaultNavData() == nullptr) {
            auto* NavMesh{CoreUObject::Cast<ARecastNavMesh>(World->SpawnActor(ARecastNavMesh::StaticClass()))};
            if (NavMesh == nullptr) {
                return nullptr;
            }
            FVector Minimum{Origin};
            FVector Maximum{Origin};
            for (const FVector& Point : Points) {
                Minimum = Minimum.Min(Point);
                Maximum = Maximum.Max(Point);
            }
            const FVector Margin{4.0f, 4.0f, 3.0f};
            const auto Preset{Capsule->GetBodyInstance().GetCollisionPreset()};
            const auto CollisionEnabled{Capsule->GetCollisionEnabled()};
            // Leave this mobile capsule out of the baked geometry.
            Capsule->SetCollisionEnabled(PhysicsRuntime::ECollisionEnabled::NoCollision);
            Core::FString Error{};
            const bool Built{NavMesh->BuildNavigation({FBox{Minimum - Margin, Maximum + Margin}}, Error)};
            Capsule->SetCollisionEnabled(CollisionEnabled);
            Capsule->SetCollisionPreset(Preset);
            if (!Built) {
                World->DestroyActor(CoreUObject::MakeObjectRef(static_cast<AActor*>(NavMesh)));
                Core::ErrorHandler::Report("Patrol", Error, Core::ErrorHandler::EErrorLevel::Warning);
                return nullptr;
            }
        }

        if (!HasPathFollowing) {
            auto Component{CoreUObject::NewObject<UPathFollowingComponent>()};
            Component->SetName("PathFollowing");
            if (!Actor.AddComponent(std::move(Component))) {
                return nullptr;
            }
        }

        auto Movement{CoreUObject::NewObject<UCharacterMovementComponent>()};
        Movement->SetName("PatrolMovement");
        Movement->EnableActorRootMovement();
        Movement->EnablePatrolStepRules();
        Movement->SetMaxWalkSpeed(1.55f);

        auto Runner{CoreUObject::NewObject<UPatrolStateTreeComponent>()};
        Runner->SetName("PatrolStateTree");
        Runner->mRuntimePatrol = true;
        Runner->mFirstPatrolPoint = Points[0];
        Runner->mSecondPatrolPoint = Points[1];
        Runner->mThirdPatrolPoint = Points[2];
        auto* AddedMovement{Movement.get()};
        auto* AddedRunner{Runner.get()};
        if (!Actor.AddComponent(std::move(Movement))) {
            return nullptr;
        }
        if (!Actor.AddComponent(std::move(Runner)) || AddedRunner->GetStateTree().GetDefinition() == nullptr) {
            AddedMovement->SetMovementMode(EMovementMode::None);
            return nullptr;
        }
        return AddedRunner;
    }

    void UPatrolStateTreeComponent::BeginPlay() {
        auto* Owner{GetOwner()};
        auto* Character{CoreUObject::Cast<Engine::ACharacter>(Owner)};
        auto* Movement{Character != nullptr ? Character->GetCharacterMovement() : nullptr};
        if (mRuntimePatrol) {
            for (const auto& Component : Owner->GetComponents()) {
                if ((Movement = CoreUObject::Cast<UCharacterMovementComponent>(Component.get())) != nullptr) {
                    break;
                }
            }
        }
        mPatrolPoints = {mFirstPatrolPoint, mSecondPatrolPoint, mThirdPatrolPoint};
        if (Movement == nullptr || (!mRuntimePatrol && Character->GetCapsuleComponent() == nullptr)
            || !std::ranges::all_of(mPatrolPoints, &FVector::IsFinite)
            || (mStateTreePath.empty() && (!std::isfinite(mArrivalPause) || mArrivalPause < 0.0f
                || !std::isfinite(mRetryPause) || mRetryPause <= 0.0f))) {
            Core::ErrorHandler::Report("Patrol", "Patrol requires a character with movement, finite patrol points and valid fallback delays.",
                Core::ErrorHandler::EErrorLevel::Warning);
            return;
        }

        std::shared_ptr<const FStateTreeDefinition> Definition{};
        if (mStateTreePath.empty()) {
            Definition = std::make_shared<const FStateTreeDefinition>(
                FStateTreeDefinition::MakePatrol(mArrivalPause, mRetryPause, mRuntimePatrol));
        } else {
            auto* Assets{GetWorld()->GetAssets()};
            Core::FString Error{};
            auto* TreeAsset{Assets != nullptr ? CoreUObject::Cast<Engine::UStateTreeAsset>(Assets->LoadRegisteredAsset(
                Core::FilePath::FromUtf8(mStateTreePath), Asset::EAssetType::StateTree, Error)) : nullptr};
            if (TreeAsset == nullptr || (Definition = TreeAsset->GetDefinition()) == nullptr) {
                Core::ErrorHandler::Report("Patrol", "Could not load StateTree '" + mStateTreePath + "'. " + Error,
                    Core::ErrorHandler::EErrorLevel::Warning);
                return;
            }
            mStateTreeAssetId = TreeAsset->GetGuid();
        }

        for (const auto& Component : Owner->GetComponents()) {
            if (auto* PathFollowing{CoreUObject::Cast<Engine::UPathFollowingComponent>(Component.get())}) {
                mPathFollowing = CoreUObject::MakeObjectRef(PathFollowing);
                break;
            }
        }

        if (!mPathFollowing.Get() || !Movement->GetPrimaryComponentTick().AddPrerequisite(GetPrimaryComponentTick())) {
            Core::ErrorHandler::Report("Patrol", "Patrol could not connect path following to the character movement tick.",
                Core::ErrorHandler::EErrorLevel::Warning);
            mPathFollowing.Reset();
            return;
        }

        mMovement = CoreUObject::MakeObjectRef(Movement);
        GetPrimaryComponentTick().SetTickEnabled(mStateTree.Start(std::move(Definition)));
    }

    void UPatrolStateTreeComponent::Tick(float DeltaTime) {
        auto* Movement{mMovement.Get()};
        auto* PathFollowing{mPathFollowing.Get()};
        if (Movement == nullptr || PathFollowing == nullptr) {
            GetPrimaryComponentTick().SetTickEnabled(false);
            return;
        }

        if (std::isfinite(DeltaTime) && DeltaTime > 0.0f) {
            mStateTree.Tick(mPatrolPoints, *Movement, *PathFollowing, DeltaTime);
            if (mStateTree.GetDebugState().mFinished) {
                GetPrimaryComponentTick().SetTickEnabled(false);
            }
        }
    }

    void UPatrolStateTreeComponent::EndPlay() {
        GetPrimaryComponentTick().SetTickEnabled(false);
        auto* PathFollowing{mPathFollowing.Get()};
        if (PathFollowing != nullptr) {
            PathFollowing->CancelMove();
        }
        mPathFollowing.Reset();
        mStateTree = {};
        mStateTreeAssetId = Core::FGuid::Null();

        if (auto* Movement{mMovement.Get()}; Movement != nullptr
            && Movement->GetPrimaryComponentTick().RemovePrerequisite(GetPrimaryComponentTick())) {
            Movement->ClearWalkingInput();
            if (Movement->IsMovingOnGround()) {
                Movement->StopMovementImmediately();
            }
        }
        mMovement.Reset();
    }

    void UPatrolStateTreeComponent::SetPatrolPaused(bool Paused) {
        auto* Movement{mMovement.Get()};
        auto* PathFollowing{mPathFollowing.Get()};
        if (!mRuntimePatrol || mStateTree.GetDefinition() == nullptr || mStateTree.GetDebugState().mFinished
            || Movement == nullptr || PathFollowing == nullptr) {
            return;
        }

        GetPrimaryComponentTick().SetTickEnabled(!Paused);
        if (Paused) {
            PathFollowing->CancelMove();
            mStateTree.RestartCurrentMove();
        }
        Movement->SetMovementMode(Paused ? EMovementMode::None : EMovementMode::Walking);
    }

    bool UPatrolStateTreeComponent::IsPatrolMoving() const {
        const auto* PathFollowing{mPathFollowing.Get()};
        return PathFollowing != nullptr && PathFollowing->HasActivePath();
    }

    const Core::FString& UPatrolStateTreeComponent::GetStateTreePath() const {
        return mStateTreePath;
    }

    const FPatrolStateTree& UPatrolStateTreeComponent::GetStateTree() const {
        return mStateTree;
    }

    const Core::FGuid& UPatrolStateTreeComponent::GetStateTreeAssetId() const {
        return mStateTreeAssetId;
    }

    bool UPatrolStateTreeComponent::SetBlackboardBoolean(Uint32 Key, bool Value) {
        return mStateTree.SetBoolean(Key, Value);
    }

    bool UPatrolStateTreeComponent::SetBlackboardVector(Uint32 Key, const FVector& Value) {
        return mStateTree.SetVector(Key, Value);
    }

    bool UPatrolStateTreeComponent::GetBlackboardBoolean(Uint32 Key) const {
        return mStateTree.GetBoolean(Key);
    }

    bool UPatrolStateTreeComponent::StartResidentRoutine() {
        if (!mRuntimePatrol || mMovement.Get() == nullptr || mPathFollowing.Get() == nullptr) {
            return false;
        }
        FStateTreeDefinition Definition{};
        Definition.mEntry = 1;
        Definition.mKeys = {
            {1, "Destination", EStateTreeKeyType::Vector},
            {2, "HasDestination", EStateTreeKeyType::Boolean},
            {3, "UseFacility", EStateTreeKeyType::Boolean},
            {4, "ActionComplete", EStateTreeKeyType::Boolean},
            {5, "EventPending", EStateTreeKeyType::Boolean},
            {6, "Interrupted", EStateTreeKeyType::Boolean},
            {7, "Carrying", EStateTreeKeyType::Boolean},
            {8, "SlotReserved", EStateTreeKeyType::Boolean}
        };
        using Task = EStateTreeTask;
        using Trigger = EStateTreeTrigger;
        using Condition = EStateTreeCondition;
        // Lua supplies a destination and completes the shared facility operation.
        // Movement, arrival, cancellation and the next job remain tree transitions.
        Definition.mStates = {
            {1, "Choose daily activity", Task::Wait, 0, 0.1f, false, 0, 0,
                {{1, 2, Trigger::Succeeded, Condition::BooleanTrue, 2}, {2, 1, Trigger::Succeeded}}},
            {2, "Walk to facility", Task::MoveTo, 1, 0, false, 240, 0,
                {{3, 8, Trigger::Tick, Condition::BooleanTrue, 6},
                 {4, 3, Trigger::Succeeded}, {5, 7, Trigger::Failed}}},
            {3, "Request facility interaction", Task::SetBoolean, 3, 0, true, 480, 0,
                {{6, 4, Trigger::Succeeded}}},
            {4, "Use facility", Task::Wait, 0, 0.1f, false, 720, 0,
                {{7, 8, Trigger::Tick, Condition::BooleanTrue, 6},
                 {8, 5, Trigger::Succeeded, Condition::BooleanTrue, 4}, {9, 4, Trigger::Succeeded}}},
            {5, "Release facility", Task::SetBoolean, 3, 0, false, 960, 0,
                {{10, 6, Trigger::Succeeded}}},
            {6, "Choose next job", Task::SetBoolean, 2, 0, false, 1200, 0,
                {{11, 1, Trigger::Succeeded}}},
            {7, "Retry blocked route", Task::Wait, 0, 0.8f, false, 480, 240,
                {{12, 5, Trigger::Succeeded}}},
            {8, "Acknowledge interruption", Task::SetBoolean, 6, 0, false, 720, 240,
                {{13, 5, Trigger::Succeeded}}}
        };
        mPathFollowing->CancelMove();
        const bool Started{mStateTree.Start(std::make_shared<const FStateTreeDefinition>(std::move(Definition)))};
        GetPrimaryComponentTick().SetTickEnabled(Started);
        return Started;
    }

}
