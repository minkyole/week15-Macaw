/**
 * @file ALevelSequenceActor.cpp
 * @brief 씬에 배치되어 시퀀스 에셋을 재생하는 액터에 대한 선언입니다.
 * @ingroup Engine
 */

#include "Engine/ALevelSequenceActor.h"
#include "Asset/FAssetManager.h"
#include "Asset/Sequence/ULevelSequence.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/Component/USceneComponent.h"
#include "Engine/UWorld.h"

#include <string>
#include <utility>

namespace Engine {

    /**
     * @brief 시퀀스를 재생하도록 액터 Tick을 켭니다.
     */
    Engine::ALevelSequenceActor::ALevelSequenceActor() {
        GetPrimaryActorTick().SetCanEverTick(true);
    }

    /**
     * @brief 액터의 기본 컴포넌트를 생성하고 루트 컴포넌트를 정합니다.
     */
    bool Engine::ALevelSequenceActor::InitializeDefaultComponents() {
        if (!GetComponents().empty()) {
            return false;
        }

        auto Root{CoreUObject::NewObject<Engine::USceneComponent>()};
        Root->SetName("Root");

        return AddComponent(std::move(Root));
    }

    /**
     * @brief 액터의 게임 실행 시작 시 호출되는 확장 지점입니다.
     */
    void Engine::ALevelSequenceActor::BeginPlay() {
        Engine::AActor::BeginPlay();

        if (mAutoPlay) {
            GetPlayer().Play();
        }
    }

    /**
     * @brief 액터의 실행 또는 허용된 편집 갱신 시 호출되는 확장 지점입니다.
     */
    void Engine::ALevelSequenceActor::Tick(float DeltaTime) {
        Engine::AActor::Tick(DeltaTime);
        mPlayer.Advance(Core::FTime::FromBase(DeltaTime));
    }

    /**
     * @brief 액터의 게임 실행 종료 시 호출되는 확장 지점입니다.
     */
    void Engine::ALevelSequenceActor::EndPlay() {
        mSequenceLoad.Reset();
        mPlayer.Reset();
        Engine::AActor::EndPlay();
    }

    /**
     * @brief 시퀀스 플레이어를 반환합니다.
     */
    Engine::FSequencePlayer& Engine::ALevelSequenceActor::GetPlayer() {
        Engine::UWorld* World{GetWorld()};
        Asset::FAssetManager* Assets{World != nullptr ? World->GetAssets() : nullptr};

        if (mPlayer.GetSequence() != nullptr || Assets == nullptr || mSequencePath.IsNull()) {
            return mPlayer;
        }

        const auto Weak{CoreUObject::MakeObjectRef(this)};
        const auto* Sequence{mSequenceLoad.Resolve<const Asset::ULevelSequence>(Assets, mSequencePath.GetPath(), [Weak] {
            if (auto* Actor{Weak.Get()}; Actor != nullptr && !Actor->IsPendingDestroy()) {
                Actor->GetPlayer();
            }
        })};

        if (Sequence == nullptr) {
            mPlayer.SetSequencePending(mSequenceLoad.IsPending());

            return mPlayer;
        }

        mPlayer.SetLooping(mLoop);
        mPlayer.SetRestoreOnFinish(mRestoreOnFinish);
        mPlayer.Initialize(Sequence, World, mBindingTargets);

        return mPlayer;
    }

    /**
     * @brief 재생할 시퀀스 에셋의 경로를 반환합니다.
     */
    const Core::FString& Engine::ALevelSequenceActor::GetSequencePath() const {
        return mSequencePath.GetPath();
    }

    bool Engine::ALevelSequenceActor::SetSequencePath(const Core::FString& Path) {
        const auto AssetPath{Core::FilePath::FromUtf8(Path)};

        if (!Path.empty() && (Core::FilePath::GetContentMount(AssetPath) == Core::FilePath::EContentMount::Invalid || AssetPath.extension() != L".masset")) {
            return false;
        }

        if (mSequencePath.GetPath() != Path) {
            const bool Playing{mPlayer.GetState() == Engine::ESequencePlayState::Playing};
            mSequenceLoad.Reset();
            mPlayer.Stop();
            mPlayer.Reset();
            mSequencePath = CoreUObject::TSoftObjectPtr<Asset::ULevelSequence>{Path};

            if (Playing && !mSequencePath.IsNull()) {
                GetPlayer().Play();
            }
        }

        return true;
    }

    /**
     * @brief 시퀀스 바인딩과 씬 객체의 연결 목록을 반환합니다.
     */
    const Core::TArray<Engine::FSequenceBindingTarget>& Engine::ALevelSequenceActor::GetBindingTargets() const {
        return mBindingTargets;
    }

    /**
     * @brief 바인딩에 씬 객체를 연결하고 기존 연결은 교체합니다.
     */
    void Engine::ALevelSequenceActor::SetBindingTarget(const Core::FGuid& BindingId, CoreUObject::TObjectRef<CoreUObject::UObject> Object) {
        RemoveBindingTarget(BindingId);

        Engine::FSequenceBindingTarget Target{};
        Target.mBindingId = BindingId;
        Target.mObject = Object;

        mBindingTargets.push_back(Target);
    }

    /**
     * @brief 바인딩의 연결을 제거합니다.
     */
    void Engine::ALevelSequenceActor::RemoveBindingTarget(const Core::FGuid& BindingId) {
        std::erase_if(mBindingTargets, [&BindingId](const Engine::FSequenceBindingTarget& Target) {
            return Target.mBindingId == BindingId;
        });
    }

}
