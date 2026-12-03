#include "ALocalNetworkPlayerController.h"
#include "Core/Input.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/ACameraActor.h"
#include "Engine/APawn.h"
#include "Engine/APlayerStart.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Game {

    ALocalNetworkPlayerController::ALocalNetworkPlayerController() {
        SetMouseLookSensitivity(0.2f);
    }

    bool ALocalNetworkPlayerController::InitializeCamera() {
        auto* World{GetWorld()};
        const auto* Level{World != nullptr ? World->GetPersistentLevel() : nullptr};
        if (Level == nullptr) {
            return false;
        }

        auto* Camera{CoreUObject::Cast<Engine::ACameraActor>(World->SpawnActor(Engine::ACameraActor::StaticClass()))};
        if (Camera == nullptr) {
            return false;
        }

        FVector Focus{};
        for (const auto& Actor : Level->GetActors()) {
            if (const auto* Start{CoreUObject::Cast<Engine::APlayerStart>(Actor.get())}) {
                Focus = Start->GetActorLocation();
                break;
            }
        }
        const FTransform View{Focus + FVector{-8.0f, 0.0f, 5.0f}, FQuat{FRotator{-28.0f, 0.0f, 0.0f}}, FVector{1.0f, 1.0f, 1.0f}};
        if (!Camera->SetActorTransform(View) || !World->SetActiveCamera(Camera->GetCameraComponent())) {
            World->DestroyActor(CoreUObject::MakeObjectRef<Engine::AActor>(Camera));
            return false;
        }

        mCamera = Camera;
        return true;
    }

    bool ALocalNetworkPlayerController::PossessReplicatedPawn(Engine::APawn& Pawn) {
        auto* World{GetWorld()};
        auto* Camera{mCamera.Get()};
        const FRotator PreviousRotation{GetControlRotation()};
        if (World == nullptr || Camera == nullptr || !Possess(&Pawn)) {
            return false;
        }
        if (!World->SetActiveCamera(Camera->GetCameraComponent())) {
            UnPossessReplicatedPawn();
            return false;
        }

        SetControlRotation(mHasPossessedPawn ? PreviousRotation : FRotator{-18.0f, GetControlRotation().yaw, 0.0f});
        mHasPossessedPawn = true;
        mMoveDirection = {};
        mPendingJump = false;
        UpdateCamera();
        return true;
    }

    void ALocalNetworkPlayerController::UnPossessReplicatedPawn() {
        if (auto* World{GetWorld()}; World != nullptr && World->GetInputTarget() == GetPawn()) {
            World->SetInputTarget(nullptr);
        }
        UnPossess();
        mMoveDirection = {};
        mPendingJump = false;
    }

    void ALocalNetworkPlayerController::Input(const Core::FInput& Input, float) {
        mMoveDirection = {};
        if (GetPawn() == nullptr || !Input.IsGameInputEnabled() || GetInputMode() == Engine::EPlayerInputMode::UIOnly) {
            mPendingJump = false;
            UpdateCamera();
            return;
        }

        if (Input.IsDown(Core::EKey::MouseRight, Core::EInputRoute::Game)) {
            const auto Delta{Input.GetMouseDelta(Core::EInputRoute::Game)};
            const auto& Rotation{GetControlRotation()};
            const float Yaw{std::remainder(Rotation.yaw + Delta.x * GetMouseLookSensitivity(), 360.0f)};
            const float Pitch{std::clamp(Rotation.pitch - Delta.y * GetMouseLookSensitivity(), -65.0f, 30.0f)};
            SetControlRotation(FRotator{Pitch, Yaw, 0.0f});
        }

        const float Forward{static_cast<float>(Input.IsDown(Core::EKey::W, Core::EInputRoute::Game)) - static_cast<float>(Input.IsDown(Core::EKey::S, Core::EInputRoute::Game))};
        const float Right{static_cast<float>(Input.IsDown(Core::EKey::D, Core::EInputRoute::Game)) - static_cast<float>(Input.IsDown(Core::EKey::A, Core::EInputRoute::Game))};
        mMoveDirection = FQuat{FRotator{0.0f, GetControlRotation().yaw, 0.0f}}.RotateVector(FVector{Forward, Right, 0.0f}.ClampedLength(1.0f));
        mPendingJump |= Input.WasPressed(Core::EKey::Space, Core::EInputRoute::Game);
        UpdateCamera();
    }

    const FVector& ALocalNetworkPlayerController::GetMoveDirection() const {
        return mMoveDirection;
    }

    bool ALocalNetworkPlayerController::ConsumeJumpInput() {
        return std::exchange(mPendingJump, false);
    }

    void ALocalNetworkPlayerController::UpdateCamera() {
        const auto* Pawn{GetPawn()};
        auto* Camera{mCamera.Get()};
        if (Pawn == nullptr || Camera == nullptr) {
            return;
        }

        const FQuat Rotation{GetControlRotation()};
        const FVector Focus{Pawn->GetActorLocation() + FVector{0.0f, 0.0f, 0.65f}};
        const FTransform View{Focus + Rotation.RotateVector(FVector{-5.0f, 0.0f, 0.0f}), Rotation, FVector{1.0f, 1.0f, 1.0f}};
        Camera->SetActorTransform(View);
    }

}
