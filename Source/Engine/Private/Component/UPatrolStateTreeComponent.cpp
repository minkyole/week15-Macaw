#include "Engine/Component/UPatrolStateTreeComponent.h"

#include "Asset/FAssetManager.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/ACharacter.h"
#include "Engine/Component/UPathFollowingComponent.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <cmath>

namespace Engine {

    UPatrolStateTreeComponent::UPatrolStateTreeComponent() {
        GetPrimaryComponentTick().SetTickEnabled(false);
    }

    void UPatrolStateTreeComponent::BeginPlay() {
        auto* Character{CoreUObject::Cast<Engine::ACharacter>(GetOwner())};
        auto* Movement{Character != nullptr ? Character->GetCharacterMovement() : nullptr};
        mPatrolPoints = {mFirstPatrolPoint, mSecondPatrolPoint, mThirdPatrolPoint};
        if (Movement == nullptr || Character->GetCapsuleComponent() == nullptr
            || !std::ranges::all_of(mPatrolPoints, &FVector::IsFinite)
            || (mStateTreePath.empty() && (!std::isfinite(mArrivalPause) || mArrivalPause < 0.0f
                || !std::isfinite(mRetryPause) || mRetryPause <= 0.0f))) {
            Core::ErrorHandler::Report("Patrol", "Patrol requires a character with movement, finite patrol points and valid fallback delays.",
                Core::ErrorHandler::EErrorLevel::Warning);
            return;
        }

        std::shared_ptr<const FStateTreeDefinition> Definition{};
        if (mStateTreePath.empty()) {
            Definition = std::make_shared<const FStateTreeDefinition>(FStateTreeDefinition::MakePatrol(mArrivalPause, mRetryPause));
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

        for (const auto& Component : Character->GetComponents()) {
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

        GetPrimaryComponentTick().SetTickEnabled(mStateTree.Start(std::move(Definition)));
    }

    void UPatrolStateTreeComponent::Tick(float DeltaTime) {
        auto* Character{CoreUObject::Cast<Engine::ACharacter>(GetOwner())};
        auto* PathFollowing{mPathFollowing.Get()};
        if (Character == nullptr || PathFollowing == nullptr) {
            GetPrimaryComponentTick().SetTickEnabled(false);
            return;
        }

        if (std::isfinite(DeltaTime) && DeltaTime > 0.0f) {
            mStateTree.Tick(mPatrolPoints, *Character, *PathFollowing, DeltaTime);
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

        if (auto* Character{CoreUObject::Cast<Engine::ACharacter>(GetOwner())}) {
            if (auto* Movement{Character->GetCharacterMovement()}; Movement != nullptr
                && Movement->GetPrimaryComponentTick().RemovePrerequisite(GetPrimaryComponentTick())) {
                Movement->ConsumeInputVector();
                if (Movement->IsMovingOnGround()) {
                    Movement->StopMovementImmediately();
                }
            }
        }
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

}
