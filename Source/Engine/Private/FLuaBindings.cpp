#include "FLuaRuntime.h"
#include "Input/FGamepadLuaBindings.h"

#include "Core/Literals/UnitLiterals.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/Math/FBox.h"
#include "Core/Math/FRotator.h"
#include "Core/Math/FQuat.h"
#include "Core/Math/FTransform.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/FReflectionRegistry.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/AActor.h"
#include "Engine/ACharacter.h"
#include "Engine/AGameMode.h"
#include "Engine/AHUD.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/APlayerController.h"
#include "Engine/APlayerStart.h"
#include "Engine/Audio/FAudioSystem.h"
#include "Engine/AStaticMeshActor.h"
#include "Engine/ACameraActor.h"
#include "Engine/ASkeletalMeshActor.h"
#include "Engine/ADecalActor.h"
#include "Engine/AParticleSystemActor.h"
#include "Engine/Component/UParticleSystemComponent.h"
#include "Engine/Component/UDecalComponent.h"
#include "Engine/FProject.h"
#include "Engine/UGameInstance.h"
#include "Engine/Component/UActorComponent.h"
#include "Engine/Component/UBillboardTextComponent.h"
#include "Engine/Component/UCameraComponent.h"
#include "Engine/Component/UCapsuleComponent.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/Component/UPathFollowingComponent.h"
#include "Engine/Component/UPatrolStateTreeComponent.h"
#include "Engine/Component/ULuaScriptComponent.h"
#include "Engine/Component/UPrimitiveComponent.h"
#include "Engine/Component/UProjectileMovementComponent.h"
#include "Engine/Component/USimpleVehicleMovementComponent.h"
#include "Engine/Component/USkeletalMeshComponent.h"
#include "Engine/Component/UStaticMeshComponent.h"
#include "Asset/UMaterial.h"
#include "Engine/Component/UVehicleMovementComponent.h"
#include "Engine/FWorldHit.h"
#include "Engine/Navigation/UNavigationSystem.h"
#include "Engine/Navigation/ARecastNavMesh.h"
#include "Engine/Landscape/ALandscapeProxy.h"
#include "Engine/Landscape/ULandscapeComponent.h"
#include "Engine/MeshPicking.h"
#include "Engine/ULevel.h"
#include "Engine/UCameraShakeModifier.h"
#include "Engine/UWorld.h"
#include "Engine/Animation/UAnimSingleNodeInstance.h"
#include "Engine/Animation/UAnimGraphInstance.h"
#include "Engine/UI/UCanvasPanel.h"
#include "Engine/UI/UImage.h"
#include "Engine/UI/UTextBlock.h"
#include "Engine/UI/UUserWidget.h"
#include "PhysicsRuntime/FPhysicsRuntime.h"
#include "PhysicsRuntime/FVehicleManager.h"

#include "Asset/Animation/UAnimSequence.h"
#include "Asset/FAssetManager.h"
#include "Asset/UTexture2D.h"
#include "Asset/UStaticMesh.h"
#include "Core/FilePath.h"

#include <PxMaterial.h>
#include <PxPhysics.h>
#include <PxRigidActor.h>
#include <PxShape.h>

#include <cmath>
#include <exception>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <tuple>

using namespace Engine;
using namespace Core::Literals;

namespace {

    /**
     * @brief Lua 소리 옵션 표({Volume, Pitch, Loop, MinDistance, MaxDistance, Rolloff})를 재생 설정으로 읽습니다.
     */
    Engine::FSoundParams ReadSoundParams(const sol::optional<sol::table>& Options) {
        Engine::FSoundParams Params{};
        if (Options) {
            Params.Volume = Options->get_or("Volume", Params.Volume);
            Params.Pitch = Options->get_or("Pitch", Params.Pitch);
            Params.Loop = Options->get_or("Loop", Params.Loop);
            Params.MinDistance = Options->get_or("MinDistance", Params.MinDistance);
            Params.MaxDistance = Options->get_or("MaxDistance", Params.MaxDistance);
            Params.Rolloff = Options->get_or("Rolloff", Params.Rolloff);
        }
        return Params;
    }

    Engine::UActorComponent* FindComponent(const Engine::AActor& Actor, const CoreUObject::UClass* Class) {
        for (const auto& Component : Actor.GetComponents()) {
            if (Component->IsA(Class)) {
                return Component.get();
            }
        }
        return nullptr;
    }

    Engine::UProjectileMovementComponent& ResolveMovement(const Engine::AActor& Actor) {
        if (auto* Movement{static_cast<Engine::UProjectileMovementComponent*>(FindComponent(Actor, Engine::UProjectileMovementComponent::StaticClass()))}) {
            return *Movement;
        }
        throw sol::error{"Actor needs a Projectile Movement component for Velocity"};
    }

    // Lua UI 테이블이 만든 HUD 텍스트와 이미지입니다. HUD가 바뀌면(씬 전환) 위젯을 새로 만듭니다.
    struct FLuaHUDTexts {
        CoreUObject::TObjectRef<Engine::AHUD> mHud{};
        Engine::UCanvasPanel* mCanvas{};
        std::map<Core::FString, Engine::UTextBlock*> mTexts{};
        std::map<Core::FString, Engine::UImage*> mImages{};
        // HUD 텍스처는 백버퍼(UNORM)에 그대로 쓰도록 sRGB 변환 없이 읽습니다.
        std::map<Core::FString, std::unique_ptr<Asset::UTexture2D>> mTextures{};

        Asset::UTexture2D* LoadTexture(Engine::UWorld& World, const Core::FString& Path) {
            if (Path.empty()) {
                return nullptr;
            }
            if (const auto Found{mTextures.find(Path)}; Found != mTextures.end()) {
                return Found->second.get();
            }

            Core::FString Error{};
            const auto* Assets{World.GetAssets()};
            const auto Resolved{Assets != nullptr ? Assets->ResolvePath(Core::FilePath::FromUtf8(Path), Error) : std::filesystem::path{}};
            auto Texture{CoreUObject::NewObject<Asset::UTexture2D>()};
            if (Resolved.empty() || Texture == nullptr || !Texture->LoadFromFile(Resolved, false)) {
                throw sol::error{"Cannot load UI texture: " + Path};
            }

            Asset::UTexture2D* Result{Texture.get()};
            mTextures.insert_or_assign(Path, std::move(Texture));
            return Result;
        }

        Engine::UWidget* FindWidget(Engine::UWorld& World, const Core::FString& Id) {
            if (Engine::UTextBlock* Block{Find(World, Id)}) {
                return Block;
            }
            const auto Found{mImages.find(Id)};
            return Found != mImages.end() ? Found->second : nullptr;
        }

        Engine::UCanvasPanel* EnsureCanvas(Engine::UWorld& World) {
            Engine::AHUD* Hud{World.GetHUD()};
            if (Hud == nullptr) {
                return nullptr;
            }
            if (mCanvas != nullptr && mHud.Get() == Hud) {
                return mCanvas;
            }

            mTexts.clear();
            mImages.clear();
            mCanvas = nullptr;

            auto Widget{CoreUObject::NewObject<Engine::UUserWidget>()};
            auto Canvas{CoreUObject::NewObject<Engine::UCanvasPanel>()};
            if (Widget == nullptr || Canvas == nullptr) {
                return nullptr;
            }

            Canvas->SetAnchors({0.0f, 0.0f}, {1.0f, 1.0f});
            Canvas->SetOffsets(0.0f, 0.0f, 0.0f, 0.0f);
            auto* RawCanvas{static_cast<Engine::UCanvasPanel*>(Widget->SetRootWidget(std::move(Canvas)))};
            if (RawCanvas == nullptr || !Hud->AddWidget(std::move(Widget), 100)) {
                return nullptr;
            }

            mHud = CoreUObject::MakeObjectRef(Hud);
            mCanvas = RawCanvas;
            return mCanvas;
        }

        Engine::UTextBlock* Find(Engine::UWorld& World, const Core::FString& Id) {
            if (EnsureCanvas(World) == nullptr) {
                return nullptr;
            }
            const auto Found{mTexts.find(Id)};
            return Found != mTexts.end() ? Found->second : nullptr;
        }
    };

    physx::PxShape* GetSinglePhysicsShape(const Engine::UPrimitiveComponent* Component) {
        const auto* Body{Component != nullptr ? Component->GetBodyInstance().GetPxRigidActor() : nullptr};
        physx::PxShape* Shape{};
        return Body != nullptr && Body->getNbShapes() == 1 && Body->getShapes(&Shape, 1) == 1 ? Shape : nullptr;
    }

}

void Engine::StopLuaMusic() {
    Engine::FAudioSystem::Get().StopMusic();
}

AActor& FLuaRuntime::FActorRef::Resolve() const {
    auto* Actor{mActor.Get()};
    if (Actor == nullptr || Actor->IsPendingDestroy()) {
        throw sol::error{"Actor is no longer valid"};
    }
    return *Actor;
}

FLuaRuntime::FLuaComponentRef::FLuaComponentRef(UActorComponent* Component)
    : mComponent(CoreUObject::MakeObjectRef(Component)) {
}

UActorComponent* FLuaRuntime::FLuaComponentRef::Get() const {
    auto* Component{mComponent.Get()};
    const auto* Owner{Component != nullptr ? Component->GetOwner() : nullptr};
    return Owner != nullptr && !Owner->IsPendingDestroy() ? Component : nullptr;
}

UActorComponent& FLuaRuntime::FLuaComponentRef::Resolve() const {
    auto* Component{Get()};
    if (Component == nullptr) {
        throw sol::error{"Component is no longer valid"};
    }
    return *Component;
}

void FLuaRuntime::RegisterBindings(sol::state_view Lua) {
    auto Vector{Lua.new_usertype<FVector>("Vector", sol::constructors<FVector(), FVector(float, float, float)>())};
    Vector["x"] = &FVector::x;
    Vector["y"] = &FVector::y;
    Vector["z"] = &FVector::z;
    Vector["Length"] = &FVector::Length;
    Vector["LengthSquared"] = &FVector::LengthSquared;
    Vector["Normalized"] = &FVector::Normalized;
    Vector[sol::meta_function::addition] = [](const FVector& Left, const FVector& Right) {
        return Left + Right;
    };
    Vector[sol::meta_function::subtraction] = [](const FVector& Left, const FVector& Right) {
        return Left - Right;
    };
    Vector[sol::meta_function::multiplication] = sol::overload([](const FVector& Value, float Scalar) {
        return Value * Scalar;
    }, [](float Scalar, const FVector& Value) {
        return Value * Scalar;
    });

    auto Rotator{Lua.new_usertype<FRotator>("Rotator", sol::constructors<FRotator(), FRotator(float, float, float)>())};
    Rotator["Pitch"] = &FRotator::pitch;
    Rotator["Yaw"] = &FRotator::yaw;
    Rotator["Roll"] = &FRotator::roll;

    auto Quat{Lua.new_usertype<FQuat>("Quat", sol::constructors<FQuat(), FQuat(const FVector&, float)>())};
    Quat["Normalized"] = &FQuat::Normalized;
    Quat["Inverse"] = &FQuat::Inverse;
    Quat["RotateVector"] = &FQuat::RotateVector;
    Quat[sol::meta_function::multiplication] = [](const FQuat& Left, const FQuat& Right) {
        return Left * Right;
    };

    auto Transform{Lua.new_usertype<FTransform>("Transform", sol::constructors<FTransform()>())};
    Transform["Location"] = &FTransform::mLocation;
    Transform["Rotation"] = &FTransform::mRotation;
    Transform["Scale"] = &FTransform::mScale;
    Transform["GetRotator"] = &FTransform::GetRotator;
    Transform["SetRotator"] = &FTransform::SetRotator;

    Lua.new_enum<Engine::EDepthOfFieldApertureShape>("DepthOfFieldApertureShape", {
        {"Circle", Engine::EDepthOfFieldApertureShape::Circle},
        {"Pentagon", Engine::EDepthOfFieldApertureShape::Pentagon},
        {"Hexagon", Engine::EDepthOfFieldApertureShape::Hexagon}
    });

    // 액터·컴포넌트에 지정할 수 있는 그룹만 노출합니다. 내부 경계 그룹은 SetTickGroup이 거부합니다.
    Lua.new_enum<Engine::ETickingGroup>("TickGroup", {
        {"PrePhysics", Engine::ETickingGroup::PrePhysics},
        {"DuringPhysics", Engine::ETickingGroup::DuringPhysics},
        {"PostPhysics", Engine::ETickingGroup::PostPhysics},
        {"PostUpdateWork", Engine::ETickingGroup::PostUpdateWork}
    });

    Lua.new_enum<Engine::EPathFollowingStatus>("PathFollowingStatus", {
        {"Idle", Engine::EPathFollowingStatus::Idle},
        {"Moving", Engine::EPathFollowingStatus::Moving},
        {"Arrived", Engine::EPathFollowingStatus::Arrived},
        {"Blocked", Engine::EPathFollowingStatus::Blocked}
    });

    auto DepthOfField{Lua.new_usertype<Engine::FDepthOfFieldSettings>("DepthOfFieldSettings", sol::constructors<Engine::FDepthOfFieldSettings()>())};
    DepthOfField["Enabled"] = &Engine::FDepthOfFieldSettings::mEnabled;
    DepthOfField["FocalDistance"] = sol::property([](const Engine::FDepthOfFieldSettings& Settings) {
        return Settings.mFocalDistance.GetBase();
    }, [](Engine::FDepthOfFieldSettings& Settings, float Meters) {
        Settings.mFocalDistance = Core::FLength::FromBase(Meters);
    });
    DepthOfField["MaxBlurRadius"] = &Engine::FDepthOfFieldSettings::mMaxBlurRadius;
    DepthOfField["FStop"] = &Engine::FDepthOfFieldSettings::mFStop;
    DepthOfField["ApertureShape"] = &Engine::FDepthOfFieldSettings::mApertureShape;
    DepthOfField["NearBlur"] = &Engine::FDepthOfFieldSettings::mNearBlur;
    DepthOfField["FarBlur"] = &Engine::FDepthOfFieldSettings::mFarBlur;

    auto Hit{Lua.new_usertype<Engine::FHitResult>("HitResult", sol::no_constructor)};
    Hit["BlockingHit"] = sol::readonly(&Engine::FHitResult::mBlockingHit);
    Hit["ImpactPoint"] = sol::readonly(&Engine::FHitResult::mImpactPoint);
    Hit["Normal"] = sol::readonly(&Engine::FHitResult::mNormal);
    Hit["Time"] = sol::readonly(&Engine::FHitResult::mTime);
    Hit["Distance"] = sol::property([](const Engine::FHitResult& Value) {
        return Value.mDistance.GetBase();
    });
    Hit["Location"] = sol::readonly(&Engine::FHitResult::mLocation);
    Hit["ImpactNormal"] = sol::readonly(&Engine::FHitResult::mImpactNormal);
    Hit["StartPenetrating"] = sol::readonly(&Engine::FHitResult::mStartPenetrating);
    Hit["PenetrationDepth"] = sol::property([](const Engine::FHitResult& Value) {
        return Value.mPenetrationDepth.GetBase();
    });
    Hit["SurfaceFriction"] = sol::property([](const Engine::FHitResult& Value) -> sol::optional<float> {
        const auto* Shape{GetSinglePhysicsShape(Value.GetComponent())};
        physx::PxMaterial* Material{};
        if (Shape != nullptr && Shape->getMaterials(&Material, 1) == 1 && Material != nullptr) {
            return Material->getDynamicFriction();
        }
        return sol::nullopt;
    });

    auto RaycastHit{Lua.new_usertype<Engine::FWorldHit>("RaycastHit", sol::no_constructor)};
    RaycastHit["IsHit"] = sol::property([](const Engine::FWorldHit& Value) {
        return Value.mActor.Get() != nullptr;
    });
    RaycastHit["Position"] = sol::readonly(&Engine::FWorldHit::mPosition);
    RaycastHit["Distance"] = sol::property([](const Engine::FWorldHit& Value) {
        return Value.mDistance.GetBase();
    });
    // 맞은 액터입니다. 맞지 않았으면 nil입니다.
    RaycastHit["Actor"] = sol::property([](const Engine::FWorldHit& Value) -> sol::optional<FActorRef> {
        const auto* Target{Value.mActor.Get()};
        if (Target == nullptr || Target->IsPendingDestroy()) {
            return sol::nullopt;
        }
        return FActorRef{Value.mActor};
    });

    auto Component{Lua.new_usertype<FLuaComponentRef>("Component", sol::no_constructor)};
    Component["IsValid"] = [](const FLuaComponentRef& Ref) {
        return Ref.Get() != nullptr;
    };
    Component["Name"] = sol::property([](const FLuaComponentRef& Ref) {
        return Ref.Resolve().GetName();
    });
    Component["Owner"] = sol::property([](const FLuaComponentRef& Ref) {
        return FActorRef{CoreUObject::MakeObjectRef(Ref.Resolve().GetOwner())};
    });
    Component["GetTickGroup"] = [](const FLuaComponentRef& Ref) {
        return Ref.Resolve().GetTickGroup();
    };
    // 변경은 다음 프레임 배치부터 적용됩니다.
    Component["SetTickGroup"] = [](const FLuaComponentRef& Ref, Engine::ETickingGroup Group) {
        return Ref.Resolve().SetTickGroup(Group);
    };
    Component["RequestPathMove"] = [](const FLuaComponentRef& Ref, const FVector& Goal) {
        Engine::UPathFollowingComponent* PathFollowing{CoreUObject::Cast<Engine::UPathFollowingComponent>(&Ref.Resolve())};
        Engine::ACharacter* Character{PathFollowing != nullptr ? CoreUObject::Cast<Engine::ACharacter>(PathFollowing->GetOwner()) : nullptr};
        return Character != nullptr && Goal.IsFinite() && PathFollowing->RequestMove(*Character, Goal);
    };
    Component["AdvancePathMove"] = [](const FLuaComponentRef& Ref, float DeltaTime) {
        Engine::UPathFollowingComponent* PathFollowing{CoreUObject::Cast<Engine::UPathFollowingComponent>(&Ref.Resolve())};
        Engine::ACharacter* Character{PathFollowing != nullptr ? CoreUObject::Cast<Engine::ACharacter>(PathFollowing->GetOwner()) : nullptr};
        return Character != nullptr ? PathFollowing->Advance(*Character, DeltaTime) : Engine::EPathFollowingStatus::Idle;
    };
    Component["CancelPathMove"] = [](const FLuaComponentRef& Ref) {
        if (Engine::UPathFollowingComponent* PathFollowing{CoreUObject::Cast<Engine::UPathFollowingComponent>(&Ref.Resolve())}) {
            PathFollowing->CancelMove();
        }
    };
    Component["SetPatrolPaused"] = [](const FLuaComponentRef& Ref, bool Paused) {
        if (auto* Patrol{CoreUObject::Cast<UPatrolStateTreeComponent>(&Ref.Resolve())}) {
            Patrol->SetPatrolPaused(Paused);
        }
    };
    Component["IsPatrolMoving"] = [](const FLuaComponentRef& Ref) {
        const auto* Patrol{CoreUObject::Cast<UPatrolStateTreeComponent>(&Ref.Resolve())};
        return Patrol != nullptr && Patrol->IsPatrolMoving();
    };
    Component["StartResidentRoutine"] = [](const FLuaComponentRef& Ref) {
        auto* Tree{CoreUObject::Cast<UPatrolStateTreeComponent>(&Ref.Resolve())};
        return Tree != nullptr && Tree->StartResidentRoutine();
    };
    Component["SetBlackboardBoolean"] = [](const FLuaComponentRef& Ref, Uint32 Key, bool Value) {
        auto* Tree{CoreUObject::Cast<UPatrolStateTreeComponent>(&Ref.Resolve())};
        return Tree != nullptr && Tree->SetBlackboardBoolean(Key, Value);
    };
    Component["GetBlackboardBoolean"] = [](const FLuaComponentRef& Ref, Uint32 Key) {
        const auto* Tree{CoreUObject::Cast<UPatrolStateTreeComponent>(&Ref.Resolve())};
        return Tree != nullptr && Tree->GetBlackboardBoolean(Key);
    };
    Component["SetBlackboardVector"] = [](const FLuaComponentRef& Ref, Uint32 Key, const FVector& Value) {
        auto* Tree{CoreUObject::Cast<UPatrolStateTreeComponent>(&Ref.Resolve())};
        return Tree != nullptr && Tree->SetBlackboardVector(Key, Value);
    };
    Component["GetStateTreeState"] = [](const FLuaComponentRef& Ref) -> Uint32 {
        const auto* Tree{CoreUObject::Cast<UPatrolStateTreeComponent>(&Ref.Resolve())};
        return Tree != nullptr ? Tree->GetStateTree().GetDebugState().mActiveState : 0;
    };
    Component["GetStateTreeReason"] = [](const FLuaComponentRef& Ref) -> Core::FString {
        const auto* Tree{CoreUObject::Cast<UPatrolStateTreeComponent>(&Ref.Resolve())};
        return Tree != nullptr ? Core::FString{Tree->GetStateTree().GetDebugState().mReason} : Core::FString{};
    };
    Component["SetAnimGraphFloat"] =[](const FLuaComponentRef& Ref, const Core::FString& Name, float Value) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->SetAnimGraphFloat(Name, Value);
    };
    Component["SetAnimGraphBool"] = [](const FLuaComponentRef& Ref, const Core::FString& Name, bool Value) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->SetAnimGraphBool(Name, Value);
    };
    Component["RestartAnimGraphPlayer"] = [](const FLuaComponentRef& Ref, const Core::FString& Name) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->RestartAnimGraphPlayer(Name);
    };
    Component["IsAnimGraphPlayerFinished"] = [](const FLuaComponentRef& Ref, const Core::FString& Name) {
        const auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->IsAnimGraphPlayerFinished(Name);
    };
    Component["GetDepthOfFieldSettings"] = [](const FLuaComponentRef& Ref) -> sol::optional<Engine::FDepthOfFieldSettings> {
        if (const auto* Camera{CoreUObject::Cast<Engine::UCameraComponent>(&Ref.Resolve())}) {
            return Camera->GetDepthOfFieldSettings();
        }

        return sol::nullopt;
    };
    Component["SetDepthOfFieldSettings"] = [](const FLuaComponentRef& Ref, const Engine::FDepthOfFieldSettings& Settings) {
        auto* Camera{CoreUObject::Cast<Engine::UCameraComponent>(&Ref.Resolve())};
        return Camera != nullptr && Camera->SetDepthOfFieldSettings(Settings);
    };
    Component["SetDepthOfFieldFocalDistance"] = [](const FLuaComponentRef& Ref, float Distance) {
        auto* Camera{CoreUObject::Cast<Engine::UCameraComponent>(&Ref.Resolve())};
        return Camera != nullptr && Camera->SetDepthOfFieldFocalDistance(Core::FLength::FromBase(Distance));
    };
    // 렌즈 값은 mm 단위로 주고받습니다. 카메라 컴포넌트가 아니면 nil 또는 false를 반환합니다.
    Component["GetFocalLength"] = [](const FLuaComponentRef& Ref) -> sol::optional<float> {
        if (const auto* Camera{CoreUObject::Cast<Engine::UCameraComponent>(&Ref.Resolve())}) {
            return Camera->GetFocalLength().GetBase() * 1000.0f;
        }

        return sol::nullopt;
    };
    Component["SetFocalLength"] = [](const FLuaComponentRef& Ref, float Millimeters) {
        auto* Camera{CoreUObject::Cast<Engine::UCameraComponent>(&Ref.Resolve())};
        return Camera != nullptr && Camera->SetFocalLength(Core::FLength::FromBase(Millimeters * 0.001f));
    };
    Component["GetSensorHeight"] = [](const FLuaComponentRef& Ref) -> sol::optional<float> {
        if (const auto* Camera{CoreUObject::Cast<Engine::UCameraComponent>(&Ref.Resolve())}) {
            return Camera->GetSensorHeight().GetBase() * 1000.0f;
        }

        return sol::nullopt;
    };
    Component["SetSensorHeight"] = [](const FLuaComponentRef& Ref, float Millimeters) {
        auto* Camera{CoreUObject::Cast<Engine::UCameraComponent>(&Ref.Resolve())};
        return Camera != nullptr && Camera->SetSensorHeight(Core::FLength::FromBase(Millimeters * 0.001f));
    };
    Component["SetUseFieldOfView"] = [](const FLuaComponentRef& Ref, bool UseFieldOfView) {
        auto* Camera{CoreUObject::Cast<Engine::UCameraComponent>(&Ref.Resolve())};
        return Camera != nullptr && Camera->SetUseFieldOfView(UseFieldOfView);
    };
    Component["SetDriveTorque"] = [](const FLuaComponentRef& Ref, float Torque, Uint32 WheelIndex) {
        auto* Movement{CoreUObject::Cast<Engine::USimpleVehicleMovementComponent>(&Ref.Resolve())};
        return Movement != nullptr && Movement->SetDriveTorque(Torque * 1_Nm, WheelIndex);
    };
    Component["SetBrakeTorque"] = [](const FLuaComponentRef& Ref, float Torque, Uint32 WheelIndex) {
        auto* Movement{CoreUObject::Cast<Engine::USimpleVehicleMovementComponent>(&Ref.Resolve())};
        return Movement != nullptr && Movement->SetBrakeTorque(Torque * 1_Nm, WheelIndex);
    };
    Component["SetSteerAngle"] = [](const FLuaComponentRef& Ref, float AngleDegrees, Uint32 WheelIndex) {
        auto* Movement{CoreUObject::Cast<Engine::USimpleVehicleMovementComponent>(&Ref.Resolve())};
        return Movement != nullptr && Movement->SetSteerAngle(AngleDegrees * 1_deg, WheelIndex);
    };
    Component["SetDriveInput"] = [](const FLuaComponentRef& Ref, float Throttle, float Brake, float Steering) {
        auto* Movement{CoreUObject::Cast<Engine::UVehicleMovementComponent>(&Ref.Resolve())};
        return Movement != nullptr && Movement->SetDriveInput(Throttle, Brake, Steering);
    };
    Component["ResetDrive"] = [](const FLuaComponentRef& Ref) {
        auto* Movement{CoreUObject::Cast<Engine::UVehicleMovementComponent>(&Ref.Resolve())};
        return Movement != nullptr && Movement->ResetDrive();
    };
    Component["SetWheelMesh"] = [](const FLuaComponentRef& Ref, Uint32 WheelIndex, sol::optional<FLuaComponentRef> MeshRef) {
        auto* Movement{CoreUObject::Cast<Engine::UVehicleMovementComponent>(&Ref.Resolve())};
        auto* Mesh{MeshRef ? CoreUObject::Cast<Engine::UStaticMeshComponent>(&MeshRef->Resolve()) : nullptr};

        // nil은 연결 해제이고, 스태틱 메시가 아닌 컴포넌트는 거부합니다.
        return Movement != nullptr && (!MeshRef || Mesh != nullptr) && Movement->SetWheelMesh(WheelIndex, Mesh);
    };
    Component["SetWheelSkeletalMesh"] = [](const FLuaComponentRef& Ref, sol::optional<FLuaComponentRef> MeshRef) {
        auto* Movement{CoreUObject::Cast<Engine::UVehicleMovementComponent>(&Ref.Resolve())};
        auto* Mesh{MeshRef ? CoreUObject::Cast<Engine::USkeletalMeshComponent>(&MeshRef->Resolve()) : nullptr};

        return Movement != nullptr && (!MeshRef || Mesh != nullptr) && Movement->SetWheelSkeletalMesh(Mesh);
    };
    Component["SetWheelBone"] = [](const FLuaComponentRef& Ref, Uint32 WheelIndex, sol::optional<Core::FString> BoneName) {
        auto* Movement{CoreUObject::Cast<Engine::UVehicleMovementComponent>(&Ref.Resolve())};

        return Movement != nullptr && Movement->SetWheelBone(WheelIndex, BoneName.value_or(Core::FString{}));
    };
    // 차종 교체용입니다. 바퀴 수와 서스펜션 값은 유지하고 위치·반지름·폭만 바꾸며, 값이 바뀌면 차량을 다시 등록합니다.
    Component["SetWheelGeometry"] = [](const FLuaComponentRef& Ref, const sol::table& Wheels) {
        auto* Movement{CoreUObject::Cast<Engine::UVehicleMovementComponent>(&Ref.Resolve())};
        if (Movement == nullptr || Wheels.size() != Movement->GetWheelSettings().size()) {
            return false;
        }

        auto Settings{Movement->GetWheelSettings()};
        for (Index_t Index{}; Index < Settings.size(); ++Index) {
            const auto Wheel{Wheels.get<sol::optional<sol::table>>(Index + 1)};
            if (!Wheel) {
                return false;
            }

            const auto Offset{Wheel->get<sol::optional<FVector>>("Offset")};
            const auto Radius{Wheel->get<sol::optional<float>>("Radius")};
            const auto Width{Wheel->get<sol::optional<float>>("Width")};
            if (!Offset || !Radius || !Width || !Offset->IsFinite()) {
                return false;
            }

            Settings[Index].mCenterOffset = *Offset;
            Settings[Index].mRadius = Core::FLength::FromBase(*Radius);
            Settings[Index].mWidth = Core::FLength::FromBase(*Width);
        }

        return Movement->SetWheelSettings(Settings);
    };
    // 스켈레톤을 먼저 바꿔 새 메시가 이전 스켈레톤과 짝지어진 포즈를 거치지 않게 합니다.
    Component["SetSkeletalMesh"] = [](const FLuaComponentRef& Ref, const Core::FString& MeshPath, const Core::FString& SkeletonPath) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};

        return Mesh != nullptr && !MeshPath.empty() && !SkeletonPath.empty() && Mesh->SetSkeletonPath(SkeletonPath) && Mesh->SetMeshPath(MeshPath);
    };
    Component["SetMaterial"] = [](const FLuaComponentRef& Ref, const Core::FString& Path) {
        auto* Mesh{CoreUObject::Cast<Engine::UMeshComponent>(Ref.Get())};
        return Mesh != nullptr && Mesh->SetMaterialPath(Path);
    };
    Component["SetSkeletalCollisionEnabled"] = [](const FLuaComponentRef& Ref, bool Enabled) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        if (Mesh == nullptr) {
            return false;
        }

        Mesh->SetCollisionEnabled(Enabled);
        return true;
    };
    Component["SetStaticMeshCollisionEnabled"] = [](const FLuaComponentRef& Ref, bool Enabled) {
        auto* Mesh{CoreUObject::Cast<Engine::UStaticMeshComponent>(&Ref.Resolve())};
        if (Mesh == nullptr) {
            return false;
        }

        Mesh->SetCollisionEnabled(Enabled);
        return true;
    };
    Component["GetBoneWorldLocation"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName) -> sol::optional<FVector> {
        const auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        FTransform Transform{};
        if (Mesh != nullptr && Mesh->GetBoneWorldTransform(Mesh->GetBoneIndex(BoneName), Transform)) {
            return Transform.mLocation;
        }
        return sol::nullopt;
    };
    // 본의 월드 위치·회전입니다. 손에 든 물건을 매 프레임 본에 맞춰 옮길 때 씁니다. 예: Mesh:GetBoneWorldTransform("mixamorig:RightHand")
    Component["GetBoneWorldTransform"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName) -> sol::optional<FTransform> {
        const auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        FTransform Transform{};
        if (Mesh != nullptr && Mesh->GetBoneWorldTransform(Mesh->GetBoneIndex(BoneName), Transform)) {
            return Transform;
        }
        return sol::nullopt;
    };
    Component["GetDriveState"] =[](const FLuaComponentRef& Ref) {
        const auto* Movement{CoreUObject::Cast<Engine::UVehicleMovementComponent>(&Ref.Resolve())};
        return Movement != nullptr ? std::tuple{Movement->GetCurrentGear(), Movement->GetForwardSpeed().GetBase()} : std::tuple{Int32{}, 0.0f};
    };
    Component["SetText"] = [](const FLuaComponentRef& Ref, const Core::FString& Text) {
        auto* Billboard{CoreUObject::Cast<Engine::UBillboardTextComponent>(&Ref.Resolve())};
        return Billboard != nullptr && Billboard->SetText(Text);
    };
    Component["SetVehicleDrivable"] = [](const FLuaComponentRef& Ref, bool Drivable) {
        const auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        auto* Body{Primitive != nullptr ? Primitive->GetBodyInstance().GetPxRigidActor() : nullptr};
        const auto Count{Body != nullptr ? Body->getNbShapes() : 0u};

        for (physx::PxU32 Index{}; Index < Count; ++Index) {
            physx::PxShape* Shape{};
            if (Body->getShapes(&Shape, 1, Index) == 1) {
                PhysicsRuntime::FVehicleManager::SetDrivableSurface(*Shape, Drivable);
            }
        }

        return Count != 0;
    };
    Component["SetPhysicsVelocity"] = [](const FLuaComponentRef& Ref, const FVector& Linear, const FVector& Angular) {
        auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        return Primitive != nullptr && Linear.IsFinite() && Angular.IsFinite() &&
               Primitive->SetPhysicsLinearVelocity(Linear) && Primitive->SetPhysicsAngularVelocity(Angular);
    };
    Component["GetPhysicsVelocity"] = [](const FLuaComponentRef& Ref) -> std::tuple<sol::optional<FVector>, sol::optional<FVector>> {
        const auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        if (Primitive == nullptr || !Primitive->IsSimulatingPhysics()) {
            return {};
        }

        return {Primitive->GetPhysicsLinearVelocity(), Primitive->GetPhysicsAngularVelocity()};
    };
    Component["GetWorldBounds"] = [](const FLuaComponentRef& Ref) -> std::tuple<sol::optional<FVector>, sol::optional<FVector>> {
        const auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        if (Primitive == nullptr) {
            return {};
        }

        const FBox Bounds{Primitive->GetWorldBounds()};
        return {Bounds.mMinimum, Bounds.mMaximum};
    };
    Component["SetPhysicsFriction"] = [](const FLuaComponentRef& Ref, float StaticFriction, float DynamicFriction) {
        auto& Target{Ref.Resolve()};
        auto* Shape{GetSinglePhysicsShape(CoreUObject::Cast<Engine::UPrimitiveComponent>(&Target))};
        auto* World{Target.GetWorld()};
        auto* Runtime{World != nullptr ? World->GetPhysicsRuntime() : nullptr};
        auto* Physics{Runtime != nullptr ? Runtime->GetPhysics() : nullptr};
        if (Shape == nullptr || Physics == nullptr || !std::isfinite(StaticFriction) || !std::isfinite(DynamicFriction) || DynamicFriction < 0.0f || StaticFriction < DynamicFriction) {
            return false;
        }

        auto* Material{Physics->createMaterial(StaticFriction, DynamicFriction, 0.0f)};
        if (Material == nullptr) {
            return false;
        }

        Material->setFrictionCombineMode(physx::PxCombineMode::eMIN);
        Shape->setMaterials(&Material, 1);
        Material->release();
        return true;
    };
    Component["AddForce"] = [](const FLuaComponentRef& Ref, const FVector& Force) {
        auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        return Primitive != nullptr && Primitive->IsSimulatingPhysics() && Force.IsFinite() && Primitive->AddForce(Force);
    };
    // Preserve the exact collision participation mode while a character's capsule is disabled for ragdoll.
    Component["GetCollisionMode"] = [](const FLuaComponentRef& Ref) -> sol::optional<int> {
        const auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        return Primitive != nullptr ? sol::optional<int>{static_cast<int>(Primitive->GetCollisionEnabled())} : sol::nullopt;
    };
    Component["SetCollisionMode"] = [](const FLuaComponentRef& Ref, int Mode) {
        auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        if (Primitive == nullptr || Mode < 0 || Mode > 3) { return false; }
        Primitive->SetCollisionEnabled(static_cast<PhysicsRuntime::ECollisionEnabled>(Mode));
        return true;
    };
    Component["SetRagdoll"] = [](const FLuaComponentRef& Ref, bool Enabled) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->SetRagdoll(Enabled);
    };
    Component["GetCapsuleHalfHeight"] = [](const FLuaComponentRef& Ref) {
        const auto* Capsule{CoreUObject::Cast<Engine::UCapsuleComponent>(Ref.Get())};
        return Capsule != nullptr ? Capsule->GetScaledCapsuleHalfHeight().GetBase() : 0.0f;
    };
    // 캐릭터 이동 컴포넌트를 스크립트가 직접 한 프레임씩 진행합니다. 스크립트 Tick 안에서 입력·이동·카메라 순서를 지키기 위해 컴포넌트 자체 Tick은 쓰지 않습니다.
    Component["SimulateCharacterMove"] = [](const FLuaComponentRef& Ref, float DeltaTime, const FVector& Input) {
        auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        if (Movement == nullptr || !std::isfinite(DeltaTime) || DeltaTime <= 0.0f || !Input.IsFinite()) {
            return false;
        }
        Movement->SetNetworkDriven(true);
        Movement->SimulateNetworkMove(DeltaTime, Input);
        return true;
    };
    Component["CharacterJump"] = [](const FLuaComponentRef& Ref) {
        auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        return Movement != nullptr && Movement->DoJump();
    };
    Component["FindNavigationRecoveryLocation"] = [](const FLuaComponentRef& Ref) -> sol::optional<FVector> {
        const auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        FVector Location{};
        if (Movement == nullptr || !Movement->FindNavigationRecoveryLocation(Location)) {
            return sol::nullopt;
        }

        return Location;
    };
    Component["IsMovingOnGround"] = [](const FLuaComponentRef& Ref) {
        const auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        return Movement != nullptr && Movement->IsMovingOnGround();
    };
    Component["GetCharacterVelocity"] = [](const FLuaComponentRef& Ref) {
        const auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        return Movement != nullptr ? Movement->GetVelocity() : FVector{};
    };
    // ResetToWalking이 true이면 텔레포트 직후처럼 걷기 상태로 되돌립니다.
    Component["StopCharacterMovement"] = [](const FLuaComponentRef& Ref, sol::optional<bool> ResetToWalking) {
        auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        if (Movement == nullptr) {
            return false;
        }
        Movement->StopMovementImmediately();
        return !ResetToWalking.value_or(false) || Movement->SetMovementMode(Engine::EMovementMode::Walking);
    };
    // 컴포넌트 자체 Tick이 이번 프레임 이동에 쓸 입력을 더합니다(순찰 NPC와 같은 방식).
    Component["AddCharacterInput"] = [](const FLuaComponentRef& Ref, const FVector& Input) {
        auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        if (Movement == nullptr || !Input.IsFinite()) {
            return false;
        }
        Movement->AddWalkingInput(Input);
        return true;
    };
    // false이면 멈추고 이동 모드를 None으로 두어 중력·바닥 판정도 하지 않습니다. true이면 걷기부터 다시 시작합니다.
    Component["SetCharacterMovementEnabled"] = [](const FLuaComponentRef& Ref, bool Enabled) {
        auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        if (Movement == nullptr) {
            return false;
        }
        if (Enabled == (Movement->GetMovementMode() != Engine::EMovementMode::None)) {
            return true;
        }
        return Movement->SetMovementMode(Enabled ? Engine::EMovementMode::Walking : Engine::EMovementMode::None);
    };
    Component["SetMaxWalkSpeed"] = [](const FLuaComponentRef& Ref, float Speed) {
        auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        return Movement != nullptr && Movement->SetMaxWalkSpeed(Speed);
    };
    // 표의 키는 컴포넌트 설정 이름(m 접두사 제외)이며, 없는 키는 그대로 둡니다.
    Component["ConfigureCharacterMovement"] = [](const FLuaComponentRef& Ref, const sol::table& Values) {
        auto* Movement{CoreUObject::Cast<Engine::UCharacterMovementComponent>(Ref.Get())};
        if (Movement == nullptr) {
            return false;
        }
        bool Applied{true};
        const auto Apply{[&Values, &Applied](const char* Key, auto Setter) {
            if (const sol::optional<float> Value{Values.get<sol::optional<float>>(Key)}) {
                Applied = Setter(*Value) && Applied;
            }
        }};
        Apply("MaxWalkSpeed", [Movement](float Value) { return Movement->SetMaxWalkSpeed(Value); });
        Apply("MaxAcceleration", [Movement](float Value) { return Movement->SetMaxAcceleration(Value); });
        Apply("BrakingDecelerationWalking", [Movement](float Value) { return Movement->SetBrakingDecelerationWalking(Value); });
        Apply("JumpZVelocity", [Movement](float Value) { return Movement->SetJumpZVelocity(Value); });
        Apply("GravityScale", [Movement](float Value) { return Movement->SetGravityScale(Value); });
        Apply("AirControl", [Movement](float Value) { return Movement->SetAirControl(Value); });
        Apply("MaxStepHeight", [Movement](float Value) { return Movement->SetMaxStepHeight(Value); });
        Apply("WalkableFloorAngle", [Movement](float Value) { return Movement->SetWalkableFloorAngle(Value); });
        if (const sol::optional<bool> Orient{Values.get<sol::optional<bool>>("OrientRotationToMovement")}) {
            Applied = Movement->SetOrientRotationToMovement(*Orient) && Applied;
        }
        return Applied;
    };
    Component["TickClientAnimation"] = [this](const FLuaComponentRef& Ref, float DeltaTime) {
        if (auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(Ref.Get())}; Mesh != nullptr && mWorld.GetNetMode() == Engine::ENetMode::Client && std::isfinite(DeltaTime) && DeltaTime >= 0.0f) {
            Mesh->SetApplyRootMotionToActor(false);
            Mesh->TickAnimation(DeltaTime);
        }
    };
    Component["SetSimulatePhysics"] = [](const FLuaComponentRef& Ref, bool Simulate) {
        auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        if (Primitive == nullptr) {
            return false;
        }

        Primitive->SetSimulatePhysics(Simulate);
        return true;
    };
    Component["SetBodySimulatePhysics"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName, bool Simulate) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->SetBodySimulatePhysics(BoneName, Simulate);
    };
    Component["SetAllBodiesBelowSimulatePhysics"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName, bool Simulate, sol::optional<bool> IncludeSelf) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->SetAllBodiesBelowSimulatePhysics(BoneName, Simulate, IncludeSelf.value_or(true));
    };
    Component["IsBodySimulatingPhysics"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName) {
        const auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->IsBodySimulatingPhysics(BoneName);
    };
    Component["SetBodyPhysicsBlendWeight"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName, float Weight) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->SetBodyPhysicsBlendWeight(BoneName, Weight);
    };
    Component["SetAllBodiesBelowPhysicsBlendWeight"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName, float Weight, sol::optional<bool> IncludeSelf) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->SetAllBodiesBelowPhysicsBlendWeight(BoneName, Weight, IncludeSelf.value_or(true));
    };
    Component["AddImpulseToBody"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName, const FVector& Impulse, sol::optional<bool> VelocityChange) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->AddImpulseToBody(BoneName, Impulse, VelocityChange.value_or(false));
    };
    Component["AddImpulseAtLocationToBody"] = [](const FLuaComponentRef& Ref, const Core::FString& BoneName, const FVector& Impulse, const FVector& Location) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->AddImpulseAtLocationToBody(BoneName, Impulse, Location);
    };
    // 파티클 시스템 컴포넌트 제어. 파티클 컴포넌트가 아니면 false/nil을 돌려줍니다.
    Component["ActivateSystem"] = [](const FLuaComponentRef& Ref, sol::optional<bool> Reset) {
        auto* Particles{CoreUObject::Cast<Engine::UParticleSystemComponent>(&Ref.Resolve())};
        if (Particles == nullptr) { return false; }
        Particles->ActivateSystem(Reset.value_or(true));
        return true;
    };
    Component["DeactivateSystem"] = [](const FLuaComponentRef& Ref) {
        auto* Particles{CoreUObject::Cast<Engine::UParticleSystemComponent>(&Ref.Resolve())};
        if (Particles == nullptr) { return false; }
        Particles->DeactivateSystem();
        return true;
    };
    Component["ResetParticles"] = [](const FLuaComponentRef& Ref) {
        auto* Particles{CoreUObject::Cast<Engine::UParticleSystemComponent>(&Ref.Resolve())};
        if (Particles == nullptr) { return false; }
        Particles->ResetParticles();
        return true;
    };
    Component["SetParticleTemplate"] = [](const FLuaComponentRef& Ref, const Core::FString& TemplatePath) {
        auto* Particles{CoreUObject::Cast<Engine::UParticleSystemComponent>(&Ref.Resolve())};
        return Particles != nullptr && Particles->SetTemplatePath(TemplatePath) && Particles->GetTemplate() != nullptr;
    };
    Component["SetBeamTarget"] = [](const FLuaComponentRef& Ref, const FVector& WorldPoint) {
        auto* Particles{CoreUObject::Cast<Engine::UParticleSystemComponent>(&Ref.Resolve())};
        if (Particles == nullptr || !WorldPoint.IsFinite()) { return false; }
        Particles->SetBeamTarget(WorldPoint);
        return true;
    };
    Component["ClearBeamTarget"] = [](const FLuaComponentRef& Ref) {
        auto* Particles{CoreUObject::Cast<Engine::UParticleSystemComponent>(&Ref.Resolve())};
        if (Particles == nullptr) { return false; }
        Particles->ClearBeamTarget();
        return true;
    };
    Component["GetActiveParticleCount"] = [](const FLuaComponentRef& Ref) -> Int32 {
        auto* Particles{CoreUObject::Cast<Engine::UParticleSystemComponent>(&Ref.Resolve())};
        return Particles != nullptr ? Particles->GetActiveParticleCount() : 0;
    };
    Component["SetHiddenInGame"] = [](const FLuaComponentRef& Ref, bool Hidden) {
        auto* Primitive{CoreUObject::Cast<Engine::UPrimitiveComponent>(&Ref.Resolve())};
        if (Primitive == nullptr) {
            return false;
        }

        Primitive->SetHiddenInGame(Hidden);
        return true;
    };
    // 이 컴포넌트의 스케일만 바꿉니다. Actor:SetActorTransform과 달리 다른 컴포넌트에 비율을 전파하지 않으며,
    // 물리 바디가 있으면 새 크기로 다시 만듭니다(차량이면 바디 재생성 이벤트로 다시 등록됩니다).
    Component["SetComponentScale"] = [](const FLuaComponentRef& Ref, const FVector& Scale) {
        auto* Scene{CoreUObject::Cast<Engine::USceneComponent>(&Ref.Resolve())};
        if (Scene == nullptr || !Scale.IsFinite() || Scale.x <= 0.0f || Scale.y <= 0.0f || Scale.z <= 0.0f) {
            return false;
        }

        FTransform Transform{Scene->GetTransform()};
        Transform.mScale = Scale;
        return Scene->SetTransform(Transform);
    };
    // 애님 그래프 대신 시퀀스 하나를 직접 재생합니다(앉기, 춤, 쓰러짐 같은 행동용). UseAnimGraph로 그래프에 돌아갑니다.
    Component["PlayAnimation"] = [](const FLuaComponentRef& Ref, const Core::FString& Path, sol::optional<bool> Looping, sol::optional<float> PlayRate) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        if (Mesh == nullptr) {
            return false;
        }

        Mesh->SetLooping(Looping.value_or(true));
        Mesh->SetPlayRate(PlayRate.value_or(1.0f));
        if (!Mesh->GetAnimClass().empty() && !Mesh->SetAnimClass("")) {
            return false;
        }
        return Mesh->SetAnimationPath(Path);
    };
    Component["BeginAnimationBlend"] = [](const FLuaComponentRef& Ref, float Duration) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        if (Mesh != nullptr) {
            Mesh->BeginAnimationBlend(Duration);
        }
    };
    Component["UseAnimGraph"] = [](const FLuaComponentRef& Ref, sol::optional<Core::FString> ClassName) {
        auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        return Mesh != nullptr && Mesh->SetAnimClass(ClassName.value_or("UAnimGraphInstance"));
    };
    Component["IsAnimationPlaying"] = [](const FLuaComponentRef& Ref) {
        const auto* Mesh{CoreUObject::Cast<Engine::USkeletalMeshComponent>(&Ref.Resolve())};
        const auto* SingleNode{Mesh != nullptr ? CoreUObject::Cast<Engine::UAnimSingleNodeInstance>(Mesh->GetAnimInstance()) : nullptr};
        return SingleNode != nullptr && SingleNode->IsPlaying();
    };
    Component["SetTextColor"] = [](const FLuaComponentRef& Ref, float R, float G, float B, sol::optional<float> A) {
        auto* Billboard{CoreUObject::Cast<Engine::UBillboardTextComponent>(&Ref.Resolve())};
        if (Billboard == nullptr) {
            return false;
        }
        Billboard->SetTextColor(FVector4{R, G, B, A.value_or(1.0f)});
        return true;
    };
    Lua["SkeletalMeshComponent"] = Lua.get<sol::table>("Component");
    Lua["CameraComponent"] = Lua.get<sol::table>("Component");

    auto Actor{Lua.new_usertype<FActorRef>("Actor", sol::no_constructor)};
    Actor["IsValid"] = [](const FActorRef& Ref) {
        const auto* Target{Ref.mActor.Get()};
        return Target != nullptr && !Target->IsPendingDestroy();
    };
    Actor["GetName"] = [](const FActorRef& Ref) {
        return Ref.Resolve().GetName();
    };
    Actor["UUID"] = sol::property([](const FActorRef& Ref) {
        return Ref.mActor.GetGuid().ToString();
    });
    Actor["GetTickGroup"] = [](const FActorRef& Ref) {
        return Ref.Resolve().GetTickGroup();
    };
    Actor["SetTickGroup"] = [](const FActorRef& Ref, Engine::ETickingGroup Group) {
        return Ref.Resolve().SetTickGroup(Group);
    };
    Actor["GetActorTransform"] =[](const FActorRef& Ref) {
        return Ref.Resolve().GetActorTransform();
    };
    Actor["SetActorTransform"] = [](const FActorRef& Ref, const FTransform& Value) {
        return Ref.Resolve().SetActorTransform(Value);
    };
    Actor["GetActorLocation"] = [](const FActorRef& Ref) {
        return Ref.Resolve().GetActorLocation();
    };
    Actor["SweepLocation"] = [](const FActorRef& Ref, const FVector& Start, const FVector& End,
        const sol::optional<FActorRef>& Ignored) {
        if (!Start.IsFinite() || !End.IsFinite()) {
            throw sol::error{"Invalid sweep location"};
        }

        auto& Owner{Ref.Resolve()};
        const auto* Root{CoreUObject::Cast<UPrimitiveComponent>(Owner.GetRootComponent())};
        const FVector Delta{End - Start};
        Engine::FHitResult Hit{};
        Hit.Init(Start, End);
        if (Root != nullptr && !Delta.IsNearlyZero()) {
            const auto* IgnoredActor{Ignored ? Ignored->mActor.Get() : nullptr};
            const PhysicsRuntime::FIgnoreBodyPredicate IgnoreActors{[&Owner, IgnoredActor](const PhysicsRuntime::FBodyInstance& Body) {
                const auto* Component{Body.GetOwnerComponent()};
                return Component != nullptr && (Component->GetOwner() == &Owner
                    || (IgnoredActor != nullptr && Component->GetOwner() == IgnoredActor));
            }};
            PhysicsRuntime::FBodySweepHit SweepHit{};
            if (Root->GetBodyInstance().Sweep(Delta, SweepHit, IgnoreActors, Start - Owner.GetActorLocation())) {
                Hit.mBlockingHit = true;
                Hit.mStartPenetrating = SweepHit.mStartPenetrating;
                Hit.mDistance = SweepHit.mDistance;
                Hit.mNormal = SweepHit.mImpactNormal;
            }
        }
        return Hit;
    };
    Actor["SetActorLocation"] = [](const FActorRef& Ref, const FVector& NewLocation, sol::optional<bool> Sweep) {
        if (!NewLocation.IsFinite()) {
            throw sol::error{"Invalid actor location"};
        }

        Engine::FHitResult Hit{};
        const bool Moved{Ref.Resolve().SetActorLocation(NewLocation, Sweep.value_or(false), &Hit)};

        return std::make_tuple(Moved, Hit);
    };
    Actor["AddActorWorldOffset"] = [](const FActorRef& Ref, const FVector& DeltaLocation, sol::optional<bool> Sweep) {
        if (!DeltaLocation.IsFinite()) {
            throw sol::error{"Invalid actor offset"};
        }

        Engine::FHitResult Hit{};
        const bool Moved{Ref.Resolve().AddActorWorldOffset(DeltaLocation, Sweep.value_or(false), &Hit)};

        return std::make_tuple(Moved, Hit);
    };
    Actor["StartPatrolStateTree"] = [](const FActorRef& Ref,
        const FVector& FirstOffset, const FVector& SecondOffset, const FVector& ThirdOffset) -> sol::optional<FLuaComponentRef> {
        auto* Patrol{UPatrolStateTreeComponent::AddRuntimePatrol(Ref.Resolve(), {FirstOffset, SecondOffset, ThirdOffset})};
        return Patrol != nullptr ? sol::optional<FLuaComponentRef>{FLuaComponentRef{Patrol}} : sol::nullopt;
    };
    // 루트가 캡슐인 액터에 캐릭터 이동 컴포넌트를 찾거나 붙입니다. 두 번째 반환값은 이번에 새로 붙였는지입니다.
    Actor["AddCharacterMovement"] = [](const FActorRef& Ref) -> std::tuple<sol::optional<FLuaComponentRef>, bool> {
        Engine::AActor& Owner{Ref.Resolve()};
        if (auto* Found{FindComponent(Owner, Engine::UCharacterMovementComponent::StaticClass())}) {
            return {FLuaComponentRef{Found}, false};
        }
        if (!Owner.GetRootComponent() || !Owner.GetRootComponent()->IsA<Engine::UCapsuleComponent>()) {
            return {sol::nullopt, false};
        }
        auto Movement{CoreUObject::NewObject<Engine::UCharacterMovementComponent>()};
        Movement->SetName("CharacterMovement");
        Movement->EnableActorRootMovement();
        auto* Added{Movement.get()};
        if (!Owner.AddComponent(std::move(Movement))) {
            return {sol::nullopt, false};
        }
        return {FLuaComponentRef{Added}, true};
    };
    Actor["GetComponentByClass"] = [](const FActorRef& Ref, const Core::FString& ClassName) -> sol::optional<FLuaComponentRef> {
        const auto* Class{CoreUObject::FReflectionRegistry::FindClass(ClassName)};
        if (Class == nullptr || !Class->IsChildOf(Engine::UActorComponent::StaticClass())) {
            throw sol::error{"Invalid component class: " + ClassName};
        }
        if (auto* Found{FindComponent(Ref.Resolve(), Class)}) {
            return FLuaComponentRef{Found};
        }
        return sol::nullopt;
    };
    Actor["GetComponentByName"] = [](const FActorRef& Ref, const Core::FString& Name) -> sol::optional<FLuaComponentRef> {
        for (const auto& Component : Ref.Resolve().GetComponents()) {
            if (Component->GetName() == Name) {
                return FLuaComponentRef{Component.get()};
            }
        }
        return sol::nullopt;
    };
    Actor["GetSkeletalMeshComponent"] =[](const FActorRef& Ref) -> sol::optional<FLuaComponentRef> {
        if (auto* Found{FindComponent(Ref.Resolve(), Engine::USkeletalMeshComponent::StaticClass())}) {
            return FLuaComponentRef{Found};
        }
        return sol::nullopt;
    };
    Actor["GetCameraComponent"] = [](const FActorRef& Ref) -> sol::optional<FLuaComponentRef> {
        if (auto* Found{FindComponent(Ref.Resolve(), Engine::UCameraComponent::StaticClass())}) {
            return FLuaComponentRef{Found};
        }
        return sol::nullopt;
    };
    Actor["Location"] = sol::property([](const FActorRef& Ref) {
        return Ref.Resolve().GetActorTransform().mLocation;
    }, [](const FActorRef& Ref, const FVector& Value) {
        auto& Target{Ref.Resolve()};
        auto Pose{Target.GetActorTransform()};
        Pose.mLocation = Value;
        if (!Target.SetActorTransform(Pose)) {
            throw sol::error{"Invalid actor transform"};
        }
    });
    Actor["Velocity"] = sol::property([](const FActorRef& Ref) {
        return ResolveMovement(Ref.Resolve()).GetVelocity();
    }, [](const FActorRef& Ref, const FVector& Value) {
        if (!ResolveMovement(Ref.Resolve()).SetVelocity(Value)) {
            throw sol::error{"Invalid movement velocity"};
        }
    });
    Actor["StopMovement"] = [](const FActorRef& Ref) {
        ResolveMovement(Ref.Resolve()).StopMovement();
    };
    Actor["PrintLocation"] = [](const FActorRef& Ref) {
        const auto& Target{Ref.Resolve()};
        const auto Location{Target.GetActorTransform().mLocation};
        std::clog << Target.GetName() << " Location " << Location.x << ' ' << Location.y << ' ' << Location.z << '\n';
    };

    auto World{Lua.create_named_table("World")};
    World["GroundPoint"] = [this](const FVector& Near) -> sol::optional<FVector> {
        if (!Near.IsFinite()) {
            return sol::nullopt;
        }
        const FRay Ray{Near + FVector{0, 0, 128}, FVector{0, 0, -1}};
        float Closest{std::numeric_limits<float>::max()};
        bool FoundTerrain{};
        for (const auto* Level : mWorld.GetActiveLevels()) {
            for (const auto& Owner : Level->GetActors()) {
                if (Owner->IsPendingDestroy() || !Owner->IsA<ALandscapeProxy>()) {
                    continue;
                }
                for (const auto& Component : Owner->GetComponents()) {
                    const auto* Tile{CoreUObject::Cast<ULandscapeComponent>(Component.get())};
                    if (Tile != nullptr && Tile->Raycast(Ray, Closest)) {
                        FoundTerrain = true;
                    }
                }
            }
        }
        if (!FoundTerrain) {
            return sol::nullopt;
        }
        // Road overlays can sit just above the heightfield. Buildings, stairs,
        // props and character capsules never participate in ground placement.
        for (const auto* Level : mWorld.GetActiveLevels()) {
            for (const auto& Owner : Level->GetActors()) {
                const auto* MeshActor{CoreUObject::Cast<AStaticMeshActor>(Owner.get())};
                const auto* Mesh{MeshActor != nullptr ? MeshActor->GetStaticMeshComponent() : nullptr};
                if (!Owner->IsPendingDestroy() && Mesh != nullptr
                    && Mesh->GetMeshPath().starts_with("Meshes/WesternDesertTown/Mesh/EnvironmentAssets/SM_Road")) {
                    RaycastMesh(&Mesh->GetMeshData(), Mesh->GetWorldMatrix(), Ray, Closest);
                }
            }
        }
        return Ray.mOrigin + Ray.mDirection * Closest + FVector{0, 0, 0.02f};
    };
    World["MeshBottomTransform"] = [this](const Core::FString& Path, FTransform Transform) {
        Core::FString Error{};
        auto* Assets{mWorld.GetAssets()};
        const auto* Mesh{Assets != nullptr ? Assets->LoadMesh(Core::FilePath::FromUtf8(Path), Error) : nullptr};
        if (Mesh == nullptr || !Transform.IsValid()) {
            throw sol::error{"Cannot align mesh to its support surface: " + Path + " " + Error};
        }
        const FBox Bounds{Mesh->GetBounds().Transformed(Transform.ToMatrix())};
        Transform.mLocation += FVector{
            Transform.mLocation.x - (Bounds.mMinimum.x + Bounds.mMaximum.x) * 0.5f,
            Transform.mLocation.y - (Bounds.mMinimum.y + Bounds.mMaximum.y) * 0.5f,
            Transform.mLocation.z - Bounds.mMinimum.z
        };
        return Transform;
    };
    Actor["GetStaticMeshPath"] = [](const FActorRef& Ref) -> sol::optional<Core::FString> {
        const auto* MeshActor{CoreUObject::Cast<AStaticMeshActor>(&Ref.Resolve())};
        const auto* Mesh{MeshActor != nullptr ? MeshActor->GetStaticMeshComponent() : nullptr};
        if (Mesh == nullptr || Mesh->GetMeshPath().empty()) {
            return sol::nullopt;
        }
        return Mesh->GetMeshPath();
    };
    Actor["GetMeshTopCenter"] = [this](const FActorRef& Ref) -> sol::optional<FVector> {
        const auto* MeshActor{CoreUObject::Cast<AStaticMeshActor>(&Ref.Resolve())};
        const auto* Component{MeshActor != nullptr ? MeshActor->GetStaticMeshComponent() : nullptr};
        auto* Assets{mWorld.GetAssets()};
        Core::FString Error{};
        const auto* Mesh{Component != nullptr && Assets != nullptr
            ? Assets->LoadMesh(Core::FilePath::FromUtf8(Component->GetMeshPath()), Error) : nullptr};
        if (Mesh == nullptr) {
            return sol::nullopt;
        }
        const auto Bounds{Mesh->GetBounds().Transformed(Component->GetWorldMatrix())};
        return FVector{(Bounds.mMinimum.x + Bounds.mMaximum.x) * 0.5f,
                       (Bounds.mMinimum.y + Bounds.mMaximum.y) * 0.5f, Bounds.mMaximum.z};
    };
    World["SpawnScriptActor"] = [this](const Core::FString& Name, const Core::FString& ScriptPath) -> sol::optional<FActorRef> {
        if (mWorld.FindActor(Name) != nullptr || mWorld.GetPersistentLevel() == nullptr) return sol::nullopt;
        auto Owner{CoreUObject::NewObject<AActor>()};
        auto Script{CoreUObject::NewObject<ULuaScriptComponent>()};
        Script->SetName("Script");
        if (!Owner->SetName(Name) || !Script->SetScriptPath(ScriptPath)
            || !Owner->AddComponent(std::move(Script))) return sol::nullopt;
        const auto Handle{CoreUObject::MakeObjectRef<AActor>(Owner)};
        return mWorld.GetPersistentLevel()->AddActor(std::move(Owner))
            ? sol::optional<FActorRef>{FActorRef{Handle}} : sol::nullopt;
    };
    World["SpawnScriptCharacter"] = [this](const Core::FString& Name, const Core::FString& Model,
        const FTransform& Transform, const Core::FString& ScriptPath, bool Player) -> sol::optional<FActorRef> {
        if (mWorld.FindActor(Name) != nullptr || !Transform.mLocation.IsFinite()
            || mWorld.GetPersistentLevel() == nullptr || mWorld.GetAssets() == nullptr) return sol::nullopt;
        auto Owner{CoreUObject::NewObject<AActor>()};
        Owner->SetName(Name);
        auto Capsule{CoreUObject::NewObject<UCapsuleComponent>()};
        Capsule->SetName("CapsuleComponent");
        Capsule->SetCapsuleSize(0.30_m, 0.90_m);
        Capsule->SetHiddenInGame(true);
        Capsule->SetCollisionPreset(PhysicsRuntime::ECollisionPreset::BlockAll);
        auto* Root{Capsule.get()};
        if (!Owner->AddComponent(std::move(Capsule)) || !Owner->SetRootComponent(Root)) return sol::nullopt;
        auto Mesh{CoreUObject::NewObject<USkeletalMeshComponent>()};
        Mesh->SetName("SkeletalMeshComponent");
        Mesh->SetCollisionEnabled(false);
        const auto Base{"Characters/" + Model + "/" + Model};
        if (!Mesh->SetMeshPath(Base + ".masset") || !Mesh->SetSkeletonPath(Base + "_Skeleton.masset")) return sol::nullopt;
        if (Player) {
            if (!Mesh->SetAnimClass("UAnimGraphInstance")) return sol::nullopt;
            auto* Graph{CoreUObject::Cast<UAnimGraphInstance>(Mesh->GetAnimInstance())};
            if (Graph == nullptr || !Graph->SetAnimGraph("Animation/AG_Player.masset")) return sol::nullopt;
        }
        auto* Visual{Mesh.get()};
        if (!Owner->AddComponent(std::move(Mesh)) || !Visual->SetAttachParent(Root)) return sol::nullopt;
        Visual->SetTransform(FTransform{FVector{0, 0, -0.9f}, FQuat{FRotator{0, -90, 0}}, FVector{1, 1, 1}});
        if (!Owner->SetActorTransform(Transform)) return sol::nullopt;
        auto Script{CoreUObject::NewObject<ULuaScriptComponent>()};
        Script->SetName("Script");
        if (!Script->SetScriptPath(ScriptPath) || !Owner->AddComponent(std::move(Script))) return sol::nullopt;
        const auto Handle{CoreUObject::MakeObjectRef<AActor>(Owner)};
        if (!mWorld.GetPersistentLevel()->AddActor(std::move(Owner))) return sol::nullopt;
        if (Player) mWorld.SetInputTarget(Handle.Get());
        return FActorRef{Handle};
    };
    World["SpawnCamera"] = [this](const Core::FString& Name) -> sol::optional<FActorRef> {
        if (mWorld.FindActor(Name) != nullptr) return sol::nullopt;
        auto* Camera{mWorld.SpawnActor(ACameraActor::StaticClass())};
        if (Camera == nullptr || !Camera->SetName(Name)) return sol::nullopt;
        return FActorRef{CoreUObject::MakeObjectRef(Camera)};
    };
    World["BuildNavigation"] = [this](const FVector& Minimum, const FVector& Maximum,
        sol::optional<sol::table> ExcludedActors) -> std::tuple<bool, Core::FString> {
        struct FCollisionRestore {
            UPrimitiveComponent* mComponent{};
            PhysicsRuntime::ECollisionPreset mPreset{};
            PhysicsRuntime::ECollisionEnabled mMode{};
        };
        struct FScopedCollisionRestore {
            Core::TArray<FCollisionRestore> mComponents{};
            ~FScopedCollisionRestore() {
                for (const auto& Value : mComponents) {
                    Value.mComponent->SetCollisionEnabled(Value.mMode);
                    Value.mComponent->SetCollisionPreset(Value.mPreset);
                }
            }
        } Restore{};
        try {
            if (!Minimum.IsFinite() || !Maximum.IsFinite() || Minimum.x >= Maximum.x
                || Minimum.y >= Maximum.y || Minimum.z >= Maximum.z) {
                return {false, "Navigation bounds are invalid"};
            }
            auto* Navigation{mWorld.GetSubsystem<UNavigationSystem>()};
            if (Navigation == nullptr) return {false, "Navigation subsystem is unavailable"};
            if (ExcludedActors) {
                for (std::size_t Index{1}; Index <= ExcludedActors->size(); ++Index) {
                    const auto Ref{ExcludedActors->get<FActorRef>(Index)};
                    for (const auto& Component : Ref.Resolve().GetComponents()) {
                        auto* Primitive{CoreUObject::Cast<UPrimitiveComponent>(Component.get())};
                        if (Primitive == nullptr) continue;
                        if (std::any_of(Restore.mComponents.begin(), Restore.mComponents.end(),
                            [Primitive](const FCollisionRestore& Value) { return Value.mComponent == Primitive; })) {
                            continue;
                        }
                        Restore.mComponents.push_back({Primitive, Primitive->GetBodyInstance().GetCollisionPreset(),
                            Primitive->GetCollisionEnabled()});
                        Primitive->SetCollisionEnabled(PhysicsRuntime::ECollisionEnabled::NoCollision);
                    }
                }
            }
            auto* NavMesh{CoreUObject::Cast<ARecastNavMesh>(Navigation->GetDefaultNavData())};
            if (NavMesh == nullptr) {
                NavMesh = CoreUObject::Cast<ARecastNavMesh>(mWorld.SpawnActor(ARecastNavMesh::StaticClass()));
            }
            if (NavMesh == nullptr) return {false, "Cannot create a Recast navigation mesh"};
            Core::FString Error{};
            const bool Built{NavMesh->BuildNavigation({FBox{Minimum, Maximum}}, Error)};
            return {Built, std::move(Error)};
        } catch (const std::exception& Error) {
            return {false, "Navigation build exception: " + Core::FString{Error.what()}};
        }
    };
    World["EnsureHUD"] = [this]() { return mWorld.EnsureHUD() != nullptr; };
    World["ShouldShowRuntimeDiagnostics"] = [this]() {
        const auto* Project{mWorld.GetProject()};
        return Project != nullptr && Project->ShouldShowRuntimeDiagnostics();
    };
    World["ReportWarning"] = [this](const Core::FString& Message) {
        Core::ErrorHandler::Report("Scene Gameplay", mWorld.GetName() + ": " + Message,
            Core::ErrorHandler::EErrorLevel::Warning);
    };
    World["GetName"] = [this]() { return mWorld.GetName(); };
    World["FindActor"] = [this](const Core::FString& Name) -> sol::optional<FActorRef> {
        if (auto* Found{mWorld.FindActor(Name)}) {
            return FActorRef{CoreUObject::MakeObjectRef(Found)};
        }
        return sol::nullopt;
    };
    World["SpawnStaticMesh"] = [this](const Core::FString& Name, const Core::FString& MeshPath, const FTransform& Transform, sol::optional<bool> CollisionEnabled) -> sol::optional<FActorRef> {
        if (MeshPath.empty() || mWorld.GetAssets() == nullptr) {
            return sol::nullopt;
        }

        auto* MeshActor{CoreUObject::Cast<Engine::AStaticMeshActor>(mWorld.SpawnActor(Engine::AStaticMeshActor::StaticClass()))};
        if (MeshActor == nullptr) {
            return sol::nullopt;
        }

        const auto Handle{CoreUObject::MakeObjectRef<Engine::AActor>(MeshActor)};
        auto* Mesh{MeshActor->GetStaticMeshComponent()};
        Mesh->SetCollisionEnabled(CollisionEnabled.value_or(false));
        if (!MeshActor->SetName(Name) || !MeshActor->SetActorTransform(Transform) || !Mesh->SetMeshPath(MeshPath)) {
            mWorld.DestroyActor(Handle);
            return sol::nullopt;
        }

        return FActorRef{Handle};
    };
    // Resolve short cinematic clips before the first cut to avoid a reference-pose flash.
    World["PreloadAnimation"] = [this](const Core::FString& Path) {
        auto* Assets{mWorld.GetAssets()};
        if (Assets == nullptr || Path.empty()) { return false; }
        Core::FString Error{};
        return Assets->LoadAnimSequence(Core::FilePath::FromUtf8(Path), Error) != nullptr;
    };
    World["GetAnimationDuration"] = [this](const Core::FString& Path) {
        auto* Assets{mWorld.GetAssets()};
        Core::FString Error{};
        const auto* Sequence{Assets != nullptr && !Path.empty() ? Assets->LoadAnimSequence(Core::FilePath::FromUtf8(Path), Error) : nullptr};
        return Sequence != nullptr ? Sequence->GetPlayLength() : 0.0;
    };
    // Presentation-only actor: no controller, gameplay registration, collision or root motion.
    World["SpawnSkeletalMesh"] = [this](const Core::FString& Name, const Core::FString& MeshPath, const Core::FString& SkeletonPath, const FTransform& Transform) -> sol::optional<FActorRef> {
        if (MeshPath.empty() || SkeletonPath.empty() || mWorld.GetAssets() == nullptr || mWorld.GetNetMode() == Engine::ENetMode::DedicatedServer) {
            return sol::nullopt;
        }
        auto* Actor{CoreUObject::Cast<Engine::ASkeletalMeshActor>(mWorld.SpawnActor(Engine::ASkeletalMeshActor::StaticClass()))};
        if (Actor == nullptr) { return sol::nullopt; }
        const auto Handle{CoreUObject::MakeObjectRef<Engine::AActor>(Actor)};
        auto* Mesh{Actor->GetSkeletalMeshComponent()};
        if (Mesh == nullptr) { mWorld.DestroyActor(Handle); return sol::nullopt; }
        Mesh->SetCollisionEnabled(false);
        Mesh->SetApplyRootMotionToActor(false);
        if (!Actor->SetName(Name) || !Actor->SetActorTransform(Transform) || !Mesh->SetSkeletonPath(SkeletonPath) || !Mesh->SetMeshPath(MeshPath)) {
            mWorld.DestroyActor(Handle);
            return sol::nullopt;
        }
        return FActorRef{Handle};
    };
    // A decal owns its component and can be moved with the ordinary actor transform API.
    World["SpawnDecal"] = [this](const Core::FString& Name, const Core::FString& TexturePath, const FTransform& Transform, const FVector& Extent) -> sol::optional<FActorRef> {
        if (TexturePath.empty() || !Extent.IsFinite() || Extent.x <= 0 || Extent.y <= 0 || Extent.z <= 0 || mWorld.GetAssets() == nullptr) {
            return sol::nullopt;
        }
        auto* DecalActor{CoreUObject::Cast<Engine::ADecalActor>(mWorld.SpawnActor(Engine::ADecalActor::StaticClass()))};
        if (DecalActor == nullptr) { return sol::nullopt; }
        const auto Handle{CoreUObject::MakeObjectRef<Engine::AActor>(DecalActor)};
        auto* Decal{DecalActor->GetDecalComponent()};
        if (Decal == nullptr || !DecalActor->SetName(Name) || !DecalActor->SetActorTransform(Transform) || !Decal->SetExtent(Extent) || !Decal->SetTexturePath(TexturePath)) {
            mWorld.DestroyActor(Handle);
            return sol::nullopt;
        }
        Decal->SetSortOrder(100);
        return FActorRef{Handle};
    };
    // 파티클 시스템 액터를 만듭니다. AutoActivate가 false면 Component:ActivateSystem()을 부를 때까지 꺼져 있습니다.
    // 예: World.SpawnParticleSystem("Muzzle", "Particles/GunBeam.masset", Transform.new(), false)
    World["SpawnParticleSystem"] = [this](const Core::FString& Name, const Core::FString& TemplatePath, const FTransform& Transform, sol::optional<bool> AutoActivate) -> sol::optional<FActorRef> {
        if (TemplatePath.empty() || mWorld.GetAssets() == nullptr) {
            return sol::nullopt;
        }
        auto* ParticleActor{CoreUObject::Cast<Engine::AParticleSystemActor>(mWorld.SpawnActor(Engine::AParticleSystemActor::StaticClass()))};
        if (ParticleActor == nullptr) { return sol::nullopt; }
        const auto Handle{CoreUObject::MakeObjectRef<Engine::AActor>(ParticleActor)};
        auto* Particles{ParticleActor->GetParticleSystemComponent()};
        if (Particles == nullptr || !ParticleActor->SetName(Name) || !ParticleActor->SetActorTransform(Transform)) {
            mWorld.DestroyActor(Handle);
            return sol::nullopt;
        }
        Particles->SetAutoActivate(AutoActivate.value_or(true));
        // 템플릿은 지연·비동기로 로드되므로 지금 없다고 실패시키지 않습니다. 경로가 틀렸을 때만 실패합니다.
        Core::FString PathError{};
        if (mWorld.GetAssets()->ResolvePath(Core::FilePath::FromUtf8(TemplatePath), PathError).empty() || !Particles->SetTemplatePath(TemplatePath)) {
            mWorld.DestroyActor(Handle);
            return sol::nullopt;
        }
        if (!Particles->IsAutoActivate()) {
            // 꺼진 채로 만들어도 템플릿 로드를 지금 시작해 두어, 나중에 ActivateSystem을 부르면 바로 보이게 합니다.
            Particles->InitializeSystem();
            Particles->DeactivateSystem();
        }
        return FActorRef{Handle};
    };
    // 이름이 Prefix로 시작하는 살아 있는 액터를 배열로 돌려줍니다. 예: World.FindActorsByPrefix("NPC_")
    World["FindActorsByPrefix"] = [this](const Core::FString& Prefix, sol::this_state State) {
        sol::table Result{sol::state_view{State}.create_table()};
        for (Engine::ULevel* Level : mWorld.GetActiveLevels()) {
            if (Level == nullptr) {
                continue;
            }
            for (const auto& Actor : Level->GetActors()) {
                if (!Actor->IsPendingDestroy() && Actor->GetName().starts_with(Prefix)) {
                    Result.add(FActorRef{CoreUObject::MakeObjectRef(Actor.get())});
                }
            }
        }
        return Result;
    };
    // 시작할 때 메시 충돌 데이터를 기다리지 않고 바로 Tick합니다. 충돌이 필요 없는 시네마틱 씬이 BeginPlay에서 부릅니다.
    World["SkipStartupCollisionWait"] = [this]() {
        mWorld.SkipStartupCollisionWait();
    };
    // 경로에 PathPart가 들어간 대기 중인 에셋 읽기를 먼저 하게 합니다. 예: World.PrioritizeLoads("Characters/")
    World["PrioritizeLoads"] = [this](const Core::FString& PathPart) {
        auto* Assets{mWorld.GetAssets()};
        return Assets != nullptr ? Assets->PrioritizeAsyncLoads(PathPart) : 0;
    };
    World["PrefetchTextures"] = [this](sol::optional<FVector> Minimum, sol::optional<FVector> Maximum) {
        Int32 Count{};
        if (mWorld.GetNetMode() == Engine::ENetMode::DedicatedServer) {
            return Count;
        }
        const bool HasRegion{Minimum.has_value() && Maximum.has_value()};
        for (Engine::ULevel* Level : mWorld.GetActiveLevels()) {
            if (Level == nullptr) {
                continue;
            }
            for (const auto& Actor : Level->GetActors()) {
                if (Actor->IsPendingDestroy()) {
                    continue;
                }
                for (const auto& Component : Actor->GetComponents()) {
                    auto* Mesh{CoreUObject::Cast<Engine::UMeshComponent>(Component.get())};
                    if (Mesh == nullptr) {
                        continue;
                    }
                    if (HasRegion) {
                        const FVector Location{Mesh->GetTransform().mLocation};
                        const FBox Bounds{Mesh->ShouldCreateRenderState() ? Mesh->GetWorldBounds() : FBox{Location, Location}};
                        if (Bounds.mMaximum.x < Minimum->x || Bounds.mMinimum.x > Maximum->x || Bounds.mMaximum.y < Minimum->y || Bounds.mMinimum.y > Maximum->y || Bounds.mMaximum.z < Minimum->z || Bounds.mMinimum.z > Maximum->z) {
                            continue;
                        }
                    }
                    if (Mesh->HasPendingRenderAssets() || Mesh->IsCollisionAssetPending()) {
                        ++Count;
                    }
                }
            }
        }
        return Count;
    };
    World["DestroyActor"] = [this](const FActorRef& Ref) {
        return mWorld.DestroyActor(Ref.mActor);
    };
    World["TraceNavigation"] = [this](const FVector& Start, const FVector& End, float VerticalExtent) -> std::tuple<sol::optional<float>, FVector> {
        const auto* Navigation{mWorld.GetSubsystem<Engine::UNavigationSystem>()};
        const auto* NavMesh{Navigation != nullptr ? CoreUObject::Cast<Engine::ARecastNavMesh>(Navigation->GetDefaultNavData()) : nullptr};
        float Fraction{};
        FVector Normal{};
        if (NavMesh == nullptr || !NavMesh->TraceNavigation(Start, End, VerticalExtent, Fraction, Normal)) {
            return {sol::nullopt, {}};
        }

        return {Fraction, Normal};
    };
    World["FindReachableNavigationPoint"] = [this](const FVector& Start, const FVector& Goal) -> sol::optional<FVector> {
        const auto* Navigation{mWorld.GetSubsystem<Engine::UNavigationSystem>()};
        if (Navigation == nullptr) {
            return sol::nullopt;
        }

        const Engine::FNavigationPath Path{Navigation->FindPath(Start, Goal)};
        if (Path.mStatus != Engine::ENavigationPathStatus::Complete || Path.mPoints.empty()) {
            return sol::nullopt;
        }

        return Path.mPoints.back();
    };
    const auto AddBillboardText = [](const FActorRef& Ref, const FVector& Offset) -> sol::optional<FLuaComponentRef> {
        auto& Owner{Ref.Resolve()};
        auto Marker{CoreUObject::NewObject<Engine::UBillboardTextComponent>()};
        if (!Marker || Owner.GetRootComponent() == nullptr) {
            return sol::nullopt;
        }

        auto* Component{Marker.get()};
        Marker->SetName("NetworkMarker");
        Marker->SetTransform({Owner.GetActorLocation() + Offset, FQuat{}, FVector{1.0f, 1.0f, 1.0f}});
        if (!Owner.AddComponent(std::move(Marker)) || !Component->SetAttachParent(Owner.GetRootComponent())) {
            return sol::nullopt;
        }

        return FLuaComponentRef{Component};
    };
    Actor["AddBillboardText"] = AddBillboardText;
    Actor["AddClientBillboardText"] = [this, AddBillboardText](const FActorRef& Ref,
        const FVector& Offset) -> sol::optional<FLuaComponentRef> {
        return mWorld.GetNetMode() == Engine::ENetMode::Client
            ? AddBillboardText(Ref, Offset) : sol::nullopt;
    };
    World["Raycast"] = [this](const FVector& Origin, const FVector& Direction, const sol::optional<FActorRef>& Ignored, const sol::optional<float>& MaxDistance) {
        return mWorld.Raycast(Origin, Direction, Ignored ? &Ignored->Resolve() : nullptr, MaxDistance.value_or(std::numeric_limits<float>::infinity()));
    };
    World["GetNetMode"] = [this]() -> const char* {
        switch (mWorld.GetNetMode()) {
        case Engine::ENetMode::DedicatedServer: return "DedicatedServer";
        case Engine::ENetMode::Client: return "Client";
        case Engine::ENetMode::ListenServer: return "ListenServer";
        case Engine::ENetMode::Standalone: return "Standalone";
        }

        return "Standalone";
    };
    World["AddPlayerStart"] = [this](const FTransform& Transform) {
        if (mWorld.GetNetMode() != Engine::ENetMode::DedicatedServer) {
            return false;
        }

        auto* Start{mWorld.SpawnActor(Engine::APlayerStart::StaticClass())};
        return Start != nullptr && Start->SetActorTransform(Transform);
    };
    World["SetServerSpawnPoints"] = [this](const sol::table& Points) {
        auto* Mode{mWorld.GetAuthGameMode()};
        const auto NetMode{mWorld.GetNetMode()};
        if (Mode == nullptr || (NetMode != Engine::ENetMode::DedicatedServer && NetMode != Engine::ENetMode::ListenServer)) {
            return false;
        }

        Core::TArray<FTransform> Transforms{};
        const std::size_t Count{Points.size()};
        Transforms.reserve(Count);
        for (std::size_t Index{1}; Index <= Count; ++Index) {
            const auto Point{Points.get<sol::optional<FTransform>>(Index)};
            if (!Point) {
                return false;
            }
            Transforms.push_back(*Point);
        }
        return Mode->SetServerSpawnPoints(std::move(Transforms));
    };
    World["SetActiveCamera"] = [this](const FActorRef& Ref) {
        auto* Camera{static_cast<Engine::UCameraComponent*>(FindComponent(Ref.Resolve(), Engine::UCameraComponent::StaticClass()))};
        return Camera != nullptr && mWorld.SetActiveCamera(Camera);
    };
    World["StartCameraShake"] = [this](const FActorRef& Target, float Duration, float Frequency, const FVector& LocationAmplitude, const FVector& RotationAmplitude, float BlendIn, float BlendOut) {
        const Engine::AActor* LocalPawn{mWorld.GetInputTarget()};
        if (LocalPawn == nullptr || Target.mActor.Get() != LocalPawn || !LocationAmplitude.IsFinite() || !RotationAmplitude.IsFinite()) {
            return false;
        }

        auto* Manager{mWorld.GetPlayerCameraManager()};
        auto* Shake{Manager != nullptr ? Manager->GetCameraShakeModifier() : nullptr};
        return Shake != nullptr && Shake->StartShake(Duration * 1_s, Frequency * 1_Hz, LocationAmplitude, RotationAmplitude, {}, BlendIn * 1_s, BlendOut * 1_s) != 0;
    };
	World["OpenScene"] = [this](const Core::FString& ScenePath) {
		return mWorld.OpenScene(ScenePath);
	};
	World["RequestLevelTransition"] = [this](const Core::FString& TargetScenePath, sol::optional<Core::FString> TargetTag) {
		return mWorld.RequestLevelTransition(TargetScenePath, TargetTag.value_or(Core::FString{}));
	};
	World["RequestLevelTransitionWithLoadingScreen"] = [this](const Core::FString& TargetScenePath, sol::optional<Core::FString> TargetTag, sol::optional<Core::FString> WidgetAssetPath) {
		Engine::FLevelTransitionRequest Request{};
		Request.mMode = Engine::ELevelTransitionMode::LoadingScreen;
		Request.mTargetScenePath = TargetScenePath;
		Request.mTargetPlayerStartTag = TargetTag.value_or(Core::FString{});
		Request.mLoadingWidgetAssetPath = WidgetAssetPath.value_or(Core::FString{});

		return mWorld.RequestLevelTransitionWithConfig(Request);
	};
	World["GetGameMode"] = [this]() -> sol::optional<FActorRef> {
		if (Engine::AGameMode* Mode{mWorld.GetAuthGameMode()}) {
			return FActorRef{CoreUObject::MakeObjectRef(Mode)};
		}

		return sol::nullopt;
	};
	World["GetPlayerController"] = [this]() -> sol::optional<FActorRef> {
		if (Engine::APlayerController* Controller{mWorld.GetFirstPlayerController()}) {
			return FActorRef{CoreUObject::MakeObjectRef(Controller)};
		}

		return sol::nullopt;
	};
	// 로컬 플레이어의 조준(컨트롤) 회전입니다. 네트워크 클라이언트처럼 엔진 카메라 붐을 쓸 때 조준 방향을 알 수 있습니다.
	// 예: local Forward = World.GetControlRotation():RotateVector(Vector.new(1, 0, 0))
	World["GetControlRotation"] = [this]() -> sol::optional<FQuat> {
		if (const Engine::APlayerController* Controller{mWorld.GetFirstPlayerController()}) {
			return FQuat{Controller->GetControlRotation()};
		}

		return sol::nullopt;
	};
	// 로컬 플레이어 캐릭터의 카메라 붐 길이(m)와 옆 이동(m, 오른쪽이 +)을 바꿉니다. 네트워크 클라이언트의 조준 시점 전환에 씁니다.
	// 예: World.SetPlayerCameraArm(2.0, 0.55)  -- 어깨 너머 조준, World.SetPlayerCameraArm(4.0, 0) -- 기본
	World["SetPlayerCameraArm"] = [this](float Length, float Side) {
		const Engine::APlayerController* Controller{mWorld.GetFirstPlayerController()};
		auto* Character{Controller != nullptr ? CoreUObject::Cast<Engine::ACharacter>(Controller->GetPawn()) : nullptr};
		Engine::USpringArmComponent* Boom{Character != nullptr ? Character->GetCameraBoom() : nullptr};
		if (Boom == nullptr || !std::isfinite(Side)) {
			return false;
		}

		return Boom->SetTargetArmLength(Length) && Boom->SetSocketOffset(FVector{0.0f, Side, 0.0f});
	};
	// 로컬 플레이어 입력을 UI 전용으로 바꿉니다("UIOnly"면 이동·시점이 멈춤, "GameOnly"면 되돌림). 설정창을 띄울 때 씁니다.
	World["SetPlayerInputMode"] = [this](const Core::FString& Mode) {
		Engine::APlayerController* Controller{mWorld.GetFirstPlayerController()};
		if (Controller == nullptr) {
			return false;
		}

		return Controller->SetInputMode(Mode == "UIOnly" ? Engine::EPlayerInputMode::UIOnly : Engine::EPlayerInputMode::GameOnly);
	};
	World["GetHUD"] = [this]() -> sol::optional<FActorRef> {
		if (Engine::AHUD* Hud{mWorld.GetHUD()}) {
			return FActorRef{CoreUObject::MakeObjectRef(Hud)};
		}

		return sol::nullopt;
	};
	World["GetSelectedPlayerPawnClass"] = [this]() -> Core::FString {
		const Engine::UGameInstance* GameInstance{mWorld.GetGameInstance()};

		return GameInstance != nullptr ? GameInstance->GetSelectedPlayerPawnClassName() : Core::FString{};
	};
	World["SetSelectedPlayerPawnClass"] = [this](const Core::FString& ClassName) {
		Engine::UGameInstance* GameInstance{mWorld.GetGameInstance()};

		return GameInstance != nullptr && GameInstance->SetSelectedPlayerPawnClassName(ClassName);
	};
	World["GetSessionValue"] = [this](const Core::FString& Key) -> sol::optional<Core::FString> {
		const Engine::UGameInstance* GameInstance{mWorld.GetGameInstance()};
		Core::FString Value{};

		if (GameInstance != nullptr && GameInstance->TryGetSessionValue(Key, Value)) {
			return Value;
		}

		return sol::nullopt;
	};
	World["SetSessionValue"] = [this](const Core::FString& Key, const Core::FString& Value) {
		Engine::UGameInstance* GameInstance{mWorld.GetGameInstance()};

		return GameInstance != nullptr && GameInstance->SetSessionValue(Key, Value);
	};

    Lua.new_enum<Core::EKey>("Key", {{"F1", Core::EKey::F1}, {"W", Core::EKey::W}, {"A", Core::EKey::A}, {"S", Core::EKey::S}, {"D", Core::EKey::D}, {"C", Core::EKey::C}, {"V", Core::EKey::V}, {"F", Core::EKey::F}, {"Q", Core::EKey::Q}, {"R", Core::EKey::R}, {"E", Core::EKey::E}, {"X", Core::EKey::X}, {"K", Core::EKey::K}, {"H", Core::EKey::H}, {"Z", Core::EKey::Z}, {"Space", Core::EKey::Space}, {"Backspace", Core::EKey::Backspace}, {"Delete", Core::EKey::Delete}, {"Shift", Core::EKey::Shift}, {"LeftShift", Core::EKey::LeftShift}, {"RightShift", Core::EKey::RightShift}, {"MouseLeft", Core::EKey::MouseLeft}, {"MouseRight", Core::EKey::MouseRight},
        {"B", Core::EKey::B}, {"G", Core::EKey::G}, {"I", Core::EKey::I}, {"J", Core::EKey::J}, {"L", Core::EKey::L}, {"M", Core::EKey::M}, {"N", Core::EKey::N}, {"O", Core::EKey::O}, {"P", Core::EKey::P}, {"T", Core::EKey::T}, {"U", Core::EKey::U}, {"Y", Core::EKey::Y},
        {"Tab", Core::EKey::Tab}, {"Enter", Core::EKey::Enter}, {"Escape", Core::EKey::Escape}, {"Control", Core::EKey::Control},
        {"Alt", Core::EKey::Alt}, {"LeftAlt", Core::EKey::LeftAlt}, {"RightAlt", Core::EKey::RightAlt}, {"MouseMiddle", Core::EKey::MouseMiddle},
        {"Digit1", static_cast<Core::EKey>('1')}, {"Digit2", static_cast<Core::EKey>('2')}, {"Digit3", static_cast<Core::EKey>('3')}});

    // 모든 스크립트가 함께 보는 테이블입니다. 스크립트마다 전역 환경이 따로라서, 캐릭터 목록이나 라운드 상태처럼 나눠 쓸 값은 여기에 둡니다.
    Engine::RegisterGamepadButtons(Lua);
    Lua["Shared"] = Lua.create_table();

    // HUD 텍스트입니다. 같은 Id로 다시 부르면 내용과 옵션만 바꿉니다.
    // 예: UI.SetText("Ammo", "Ammo 10", {AnchorX = 1, AnchorY = 1, X = -20, Y = -20, AlignX = 1, AlignY = 1, Size = 28, Align = "Right"})
    auto HUDTexts{std::make_shared<FLuaHUDTexts>()};
    auto UI{Lua.create_named_table("UI")};
    UI["SetText"] = [this, HUDTexts](const Core::FString& Id, const Core::FString& Text, sol::optional<sol::table> Options) {
        Engine::UCanvasPanel* Canvas{HUDTexts->EnsureCanvas(mWorld)};
        if (Canvas == nullptr) {
            return false;
        }

        Engine::UTextBlock* Block{HUDTexts->Find(mWorld, Id)};
        if (Block == nullptr) {
            Block = static_cast<Engine::UTextBlock*>(Canvas->AddChild(CoreUObject::NewObject<Engine::UTextBlock>()));
            if (Block == nullptr) {
                return false;
            }
            HUDTexts->mTexts.insert_or_assign(Id, Block);
            Block->SetAnchors({0.5f, 0.5f}, {0.5f, 0.5f});
            Block->SetOffsets(0.0f, 0.0f, 600.0f, 40.0f);
            Block->SetAlignment({0.5f, 0.5f});
            Block->SetHorizontalAlignment(Engine::EWidgetHorizontalAlignment::Center);
        }

        if (Options) {
            const auto& Values{*Options};
            const FVector2 Anchor{Values.get_or("AnchorX", 0.5f), Values.get_or("AnchorY", 0.5f)};
            Block->SetAnchors(Anchor, Anchor);
            Block->SetOffsets(Values.get_or("X", 0.0f), Values.get_or("Y", 0.0f), Values.get_or("Width", 600.0f), Values.get_or("Height", 40.0f));
            Block->SetAlignment({Values.get_or("AlignX", 0.5f), Values.get_or("AlignY", 0.5f)});
            if (const auto Size{Values.get<sol::optional<float>>("Size")}) {
                Block->SetFontSize(*Size);
            }
            if (const auto Align{Values.get<sol::optional<Core::FString>>("Align")}) {
                Block->SetHorizontalAlignment(*Align == "Left" ? Engine::EWidgetHorizontalAlignment::Left : *Align == "Right" ? Engine::EWidgetHorizontalAlignment::Right : Engine::EWidgetHorizontalAlignment::Center);
            }
            if (const auto Color{Values.get<sol::optional<sol::table>>("Color")}) {
                Block->SetColorAndOpacity(FVector4{Color->get_or(1, 1.0f), Color->get_or(2, 1.0f), Color->get_or(3, 1.0f), Color->get_or(4, 1.0f)});
            }
            if (const auto Z{Values.get<sol::optional<Int32>>("Z")}) {
                Block->SetZOrder(*Z);
            }
        }

        Block->SetVisibility(Engine::ESlateVisibility::HitTestInvisible);
        return Block->SetText(Text);
    };
    // HUD 이미지입니다. Texture는 Content 기준 PNG 경로이고 ""이면 단색 사각형입니다.
    // Options는 SetText와 같은 배치(AnchorX, AnchorY, X, Y, Width, Height, AlignX, AlignY, Z)에 Color, UV = {U0, V0, U1, V1}을 더합니다.
    // 예: UI.SetImage("Frame", "UI/Frame.png", {AnchorX = 0, AnchorY = 0, X = 20, Y = 20, Width = 200, Height = 80, AlignX = 0, AlignY = 0})
    UI["SetImage"] = [this, HUDTexts](const Core::FString& Id, const Core::FString& Texture, sol::optional<sol::table> Options) {
        Engine::UCanvasPanel* Canvas{HUDTexts->EnsureCanvas(mWorld)};
        if (Canvas == nullptr) {
            return false;
        }

        Engine::UImage* Image{};
        if (const auto Found{HUDTexts->mImages.find(Id)}; Found != HUDTexts->mImages.end()) {
            Image = Found->second;
        } else {
            Image = static_cast<Engine::UImage*>(Canvas->AddChild(CoreUObject::NewObject<Engine::UImage>()));
            if (Image == nullptr) {
                return false;
            }
            HUDTexts->mImages.insert_or_assign(Id, Image);
            Image->SetAnchors({0.5f, 0.5f}, {0.5f, 0.5f});
            Image->SetOffsets(0.0f, 0.0f, 64.0f, 64.0f);
            Image->SetAlignment({0.5f, 0.5f});
        }

        Image->SetTexture(HUDTexts->LoadTexture(mWorld, Texture));

        if (Options) {
            const auto& Values{*Options};
            if (Values.get_or("Stretch", false)) {
                // 화면 전체를 덮습니다(비네트, 어둡게 깔기).
                Image->SetAnchors({0.0f, 0.0f}, {1.0f, 1.0f});
                Image->SetOffsets(0.0f, 0.0f, 0.0f, 0.0f);
                Image->SetAlignment({0.0f, 0.0f});
            } else {
                const FVector2 Anchor{Values.get_or("AnchorX", 0.5f), Values.get_or("AnchorY", 0.5f)};
                Image->SetAnchors(Anchor, Anchor);
                Image->SetOffsets(Values.get_or("X", 0.0f), Values.get_or("Y", 0.0f), Values.get_or("Width", 64.0f), Values.get_or("Height", 64.0f));
                Image->SetAlignment({Values.get_or("AlignX", 0.5f), Values.get_or("AlignY", 0.5f)});
            }
            if (const auto Color{Values.get<sol::optional<sol::table>>("Color")}) {
                Image->SetColorAndOpacity(FVector4{Color->get_or(1, 1.0f), Color->get_or(2, 1.0f), Color->get_or(3, 1.0f), Color->get_or(4, 1.0f)});
            }
            if (const auto UV{Values.get<sol::optional<sol::table>>("UV")}) {
                Image->SetUVRect(FVector4{UV->get_or(1, 0.0f), UV->get_or(2, 0.0f), UV->get_or(3, 1.0f), UV->get_or(4, 1.0f)});
            }
            if (const auto Z{Values.get<sol::optional<Int32>>("Z")}) {
                Image->SetZOrder(*Z);
            }
        }

        return Image->SetVisibility(Engine::ESlateVisibility::HitTestInvisible);
    };
    // HUD를 그린 화면 크기(픽셀)입니다. 첫 프레임 전이나 HUD가 없으면 0, 0.
    UI["GetScreenSize"] = [this]() {
        const Engine::AHUD* Hud{mWorld.GetHUD()};
        const FVector2 Size{Hud != nullptr ? Hud->GetLastViewportSize() : FVector2{}};
        return std::make_tuple(Size.x, Size.y);
    };
    UI["SetVisible"] = [this, HUDTexts](const Core::FString& Id, bool Visible) {
        Engine::UWidget* Widget{HUDTexts->FindWidget(mWorld, Id)};
        return Widget != nullptr && Widget->SetVisibility(Visible ? Engine::ESlateVisibility::HitTestInvisible : Engine::ESlateVisibility::Collapsed);
    };
    UI["SetColor"] = [this, HUDTexts](const Core::FString& Id, float R, float G, float B, sol::optional<float> A) {
        const FVector4 Color{R, G, B, A.value_or(1.0f)};
        if (Engine::UTextBlock* Block{HUDTexts->Find(mWorld, Id)}) {
            return Block->SetColorAndOpacity(Color);
        }
        const auto Found{HUDTexts->mImages.find(Id)};
        return Found != HUDTexts->mImages.end() && Found->second->SetColorAndOpacity(Color);
    };
    // 이미 만든 텍스트나 이미지의 자리만 옮깁니다(크기는 그대로). 예: 동작 메뉴 강조, 진행 막대.
    UI["SetRect"] = [this, HUDTexts](const Core::FString& Id, float X, float Y, sol::optional<float> Width, sol::optional<float> Height) {
        Engine::UWidget* Widget{HUDTexts->FindWidget(mWorld, Id)};
        if (Widget == nullptr) {
            return false;
        }
        const auto& Data{Widget->GetAnchorData()};
        Widget->SetOffsets(X, Y, Width.value_or(Data.mOffsetRight), Height.value_or(Data.mOffsetBottom));
        return true;
    };

    // 소리를 재생합니다. 경로는 스크립트처럼 Content 기준이며 wav, mp3, flac을 읽습니다.
    // 배경 음악은 한 곡만 스트리밍하고, 효과음은 여러 개를 동시에 재생합니다. 3D 효과음은 월드 카메라 위치에서 들립니다.
    auto Audio{Lua.create_named_table("Audio")};
    const auto ResolveSound{[this](const Core::FString& Path) -> std::filesystem::path {
        Core::FString Error{};
        const auto* Assets{mWorld.GetAssets()};
        const auto Resolved{Assets != nullptr ? Assets->ResolvePath(Core::FilePath::FromUtf8(Path), Error) : std::filesystem::path{}};
        std::error_code Missing{};
        if (Resolved.empty() || !std::filesystem::is_regular_file(Resolved, Missing)) {
            throw sol::error{"Cannot find sound file: " + Path};
        }
        return Resolved;
    }};
    // 전용 서버에는 듣는 사람이 없으므로 효과음을 내지 않습니다.
    const auto Silent{[this] { return mWorld.GetNetMode() == Engine::ENetMode::DedicatedServer; }};
    const auto ToHandle{[](Uint64 Handle) -> sol::optional<Uint64> {
        return Handle != 0 ? sol::optional<Uint64>{Handle} : sol::nullopt;
    }};

    // 예: Audio.PlayMusic("Audio/BGM.mp3", 0.8, true, 5) — 5초 지점부터
    Audio["PlayMusic"] = [ResolveSound](const Core::FString& Path, sol::optional<float> Volume, sol::optional<bool> Loop, sol::optional<float> StartSeconds) {
        return Engine::FAudioSystem::Get().PlayMusic(ResolveSound(Path), Volume.value_or(1.0f), Loop.value_or(true), StartSeconds.value_or(0.0f));
    };
    Audio["SetMusicVolume"] = [](float Volume) {
        Engine::FAudioSystem::Get().SetMusicVolume(Volume);
    };
    Audio["StopMusic"] = [] {
        StopLuaMusic();
    };

    // 예: Audio.PlaySound("Audio/Click.wav", {Volume = 0.5})
    Audio["PlaySound"] = [this, ResolveSound, Silent, ToHandle](const Core::FString& Path, sol::optional<sol::table> Options) -> sol::optional<Uint64> {
        if (Silent()) { return sol::nullopt; }
        return ToHandle(Engine::FAudioSystem::Get().Play2D(ResolveSound(Path), &mWorld, ReadSoundParams(Options)));
    };
    // 예: Audio.PlaySoundAtLocation("Audio/Slap.wav", Actor:GetActorLocation(), {MinDistance = 2, MaxDistance = 30})
    Audio["PlaySoundAtLocation"] = [this, ResolveSound, Silent, ToHandle](const Core::FString& Path, const FVector& Location, sol::optional<sol::table> Options) -> sol::optional<Uint64> {
        if (Silent()) { return sol::nullopt; }
        return ToHandle(Engine::FAudioSystem::Get().PlayAtLocation(ResolveSound(Path), &mWorld, Location, ReadSoundParams(Options)));
    };
    // 예: Audio.PlaySoundAttached("Audio/Footstep.wav", Actor, {Loop = true})
    Audio["PlaySoundAttached"] = [this, ResolveSound, Silent, ToHandle](const Core::FString& Path, const FActorRef& Ref, sol::optional<sol::table> Options) -> sol::optional<Uint64> {
        if (Silent()) { return sol::nullopt; }
        return ToHandle(Engine::FAudioSystem::Get().PlayAttached(ResolveSound(Path), &mWorld, Ref.Resolve(), ReadSoundParams(Options)));
    };
    Audio["StopSound"] = [](Uint64 Handle) {
        return Engine::FAudioSystem::Get().Stop(Handle);
    };
    Audio["IsSoundPlaying"] = [](Uint64 Handle) {
        return Engine::FAudioSystem::Get().IsPlaying(Handle);
    };
    Audio["SetSoundVolume"] = [](Uint64 Handle, float Volume) {
        return Engine::FAudioSystem::Get().SetVolume(Handle, Volume);
    };
    Audio["SetSoundLocation"] = [](Uint64 Handle, const FVector& Location) {
        return Engine::FAudioSystem::Get().SetLocation(Handle, Location);
    };

    auto Input{Lua.create_named_table("Input")};
    BindInput(Input, {});
}

void FLuaRuntime::BindInput(sol::table& Input, CoreUObject::TObjectRef<Engine::AActor> Owner) {
    Input["IsDown"] = [this, Owner](Core::EKey Key) {
        return CanReadInput(Owner) && mFrameInput.IsDown(Key, Core::EInputRoute::Game);
    };
    Input["WasPressed"] = [this, Owner](Core::EKey Key) {
        return CanReadInput(Owner) && mFrameInput.WasPressed(Key, Core::EInputRoute::Game);
    };
    Input["GetMouseDelta"] = [this, Owner] {
        const FVector2 Delta{CanReadInput(Owner) ? mFrameInput.GetMouseDelta(Core::EInputRoute::Game) : FVector2{}};
        return std::tuple{Delta.x, Delta.y};
    };
    Engine::BindGamepadInput(Input, mFrameInput, [this, Owner] { return CanReadInput(Owner); });
}

bool FLuaRuntime::CanReadInput(CoreUObject::TObjectRef<Engine::AActor> Owner) const {
    if (mWorld.GetNetMode() != Engine::ENetMode::ListenServer) {
        return true;
    }

    const auto* Actor{Owner.Get()};
    const auto* Controller{mWorld.GetFirstPlayerController()};
    return Actor != nullptr && Controller != nullptr && (Actor == Controller || Actor == Controller->GetPawn());
}
